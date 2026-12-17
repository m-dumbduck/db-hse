#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "db/access/lsm/lsm.h"
#include "db/access/lsm/sstable.h"
#include "db/access/lsm/types.h"
#include "db/common/stream.h"

namespace db::lsm {

// Test implementation of ILevelsProvider that stores SSTables in memory
class TestVectorLevelsProvider final : public ILevelsProvider {
 public:
  size_t NumLevels() const override { return levels_.size(); }

  size_t NumTables(size_t level_index) const override {
    if (level_index >= levels_.size()) {
      return 0;
    }
    return levels_[level_index].size();
  }

  std::shared_ptr<const db::IFile> GetTableFile(size_t level_index, size_t table_index) const override {
    if (visit_counters_.size() <= level_index) {
      visit_counters_.resize(level_index + 1, 0);
    }
    ++visit_counters_[level_index];
    ++total_visits_;

    auto result = levels_.at(level_index).at(table_index);
    total_bytes_read_ += result->Size();

    return result;
  }

  void InsertTableFile(size_t level_index, size_t table_index, std::shared_ptr<const db::IFile> file,
                       SSTableMetadata metadata) override {
    // Auto-create levels as needed
    if (levels_.size() <= level_index) {
      levels_.resize(level_index + 1);
      metadata_.resize(level_index + 1);
    }
    auto& v = levels_[level_index];
    auto& m = metadata_[level_index];
    if (table_index > v.size()) {
      table_index = v.size();
    }
    if (file) {
      total_bytes_inserted_ += file->Size();
    }
    v.insert(v.begin() + table_index, std::move(file));
    m.insert(m.begin() + table_index, std::move(metadata));
  }

  void EraseTable(size_t level_index, size_t table_index) override {
    auto& v = levels_.at(level_index);
    auto& m = metadata_.at(level_index);
    v.erase(v.begin() + table_index);
    m.erase(m.begin() + table_index);
  }

  const SSTableMetadata& GetTableMetadata(size_t level_index, size_t table_index) const override {
    return metadata_.at(level_index).at(table_index);
  }

  // Access to a table that is not accounted in the visit / bytes-read counters (for invariant checks).
  std::shared_ptr<const db::IFile> PeekFile(size_t level_index, size_t table_index) const {
    return levels_.at(level_index).at(table_index);
  }

  void ResetVisitCounters() {
    total_visits_ = 0;
    std::fill(visit_counters_.begin(), visit_counters_.end(), 0);
  }

  uint64_t TotalVisits() const { return total_visits_; }

  const std::vector<uint64_t>& VisitsByLevel() const { return visit_counters_; }

  void ResetBytesInserted() { total_bytes_inserted_ = 0; }

  uint64_t TotalBytesInserted() const { return total_bytes_inserted_; }

  uint64_t TotalBytesRead() const { return total_bytes_read_; }

 private:
  std::vector<std::vector<std::shared_ptr<const db::IFile>>> levels_;
  std::vector<std::vector<SSTableMetadata>> metadata_;
  mutable std::vector<uint64_t> visit_counters_;
  mutable uint64_t total_visits_ = 0;
  mutable uint64_t total_bytes_inserted_ = 0;
  mutable uint64_t total_bytes_read_ = 0;
};

// Generate a random key with length between min_len and max_len
inline UserKey GenerateRandomKey(std::mt19937& rng, int min_len = 7, int max_len = 11) {
  std::uniform_int_distribution<int> len_dist(min_len, max_len);
  std::uniform_int_distribution<uint8_t> byte_dist(0, 255);

  int length = len_dist(rng);
  UserKey key;
  key.reserve(length);
  for (int i = 0; i < length; i++) {
    key.push_back(byte_dist(rng));
  }
  return key;
}

// Collect all elements from a stream into a vector
template <typename T>
std::vector<T> CollectAll(IStream<T>& stream) {
  std::vector<T> result;
  while (auto val = stream.Next()) {
    result.push_back(*val);
  }
  return result;
}

// Check table contents, metadata, and (optionally) sorted, disjoint ranges on levels >= 1.
// Do not prescribe the age ordering of versions across files or levels: Get/Scan correctness
// is checked against the model, including reads at protected historical sequence numbers.
inline void CheckInvariants(const TestVectorLevelsProvider& provider, const ISSTableSerializer& factory,
                            bool disjoint_deep_levels) {
  for (size_t level = 0; level < provider.NumLevels(); ++level) {
    for (size_t index = provider.NumTables(level); index-- > 0;) {
      SCOPED_TRACE("level " + std::to_string(level) + " table " + std::to_string(index));
      const SSTableMetadata& metadata = provider.GetTableMetadata(level, index);
      auto reader = factory.FromFile(provider.PeekFile(level, index));
      auto scan = reader->MakeScan();

      std::optional<InternalKey> previous;
      UserKey min_key;
      UserKey max_key;
      uint64_t max_sequence = 0;
      while (auto entry = scan->Next()) {
        const InternalKey& key = entry->first;
        if (previous.has_value()) {
          ASSERT_TRUE(*previous < key) << "entries are not strictly sorted";
        } else {
          min_key = key.user_key;
        }
        max_key = key.user_key;
        max_sequence = std::max(max_sequence, key.sequence_number);
        previous = key;
      }
      ASSERT_TRUE(previous.has_value()) << "empty table must not be stored";
      EXPECT_EQ(metadata.min_key, min_key);
      EXPECT_EQ(metadata.max_key, max_key);
      EXPECT_EQ(metadata.max_sequence_number, max_sequence);
      EXPECT_EQ(metadata.file_size, provider.PeekFile(level, index)->Size());
    }

    if (disjoint_deep_levels && level >= 1) {
      for (size_t index = 1; index < provider.NumTables(level); ++index) {
        EXPECT_LT(provider.GetTableMetadata(level, index - 1).max_key, provider.GetTableMetadata(level, index).min_key)
            << "tables overlap on level " << level << " at index " << index;
      }
    }
  }
}

}  // namespace db::lsm
