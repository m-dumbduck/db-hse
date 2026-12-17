#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include "db/access/lsm/sstable.h"
#include "db/access/lsm/types.h"
#include "db/common/stream.h"
#include "db/storage/file.h"

namespace db::lsm {

// Protects reads at every sequence number from SequenceNumber() through the current number
class HistoryPin {
 public:
  HistoryPin(HistoryPin&&) noexcept = default;
  HistoryPin& operator=(HistoryPin&&) noexcept = default;
  HistoryPin(const HistoryPin&) = delete;
  HistoryPin& operator=(const HistoryPin&) = delete;

  uint64_t SequenceNumber() const { return sequence_number_; }

 private:
  friend class HistoryRegistry;
  HistoryPin(uint64_t sequence_number, std::shared_ptr<const void> registration)
      : sequence_number_(sequence_number), registration_(std::move(registration)) {}

  uint64_t sequence_number_;
  std::shared_ptr<const void> registration_;
};

class HistoryRegistry {
 public:
  HistoryPin Pin(uint64_t sequence_number) {
    return HistoryPin(sequence_number, std::make_shared<Registration>(boundaries_, sequence_number));
  }

  uint64_t Oldest(uint64_t current) const { return boundaries_->empty() ? current : *boundaries_->begin(); }

 private:
  struct Registration {
    Registration(std::shared_ptr<std::multiset<uint64_t>> boundaries, uint64_t sequence_number)
        : boundaries(std::move(boundaries)), position(this->boundaries->insert(sequence_number)) {}
    ~Registration() { boundaries->erase(position); }

    std::shared_ptr<std::multiset<uint64_t>> boundaries;
    std::multiset<uint64_t>::iterator position;
  };

  std::shared_ptr<std::multiset<uint64_t>> boundaries_ = std::make_shared<std::multiset<uint64_t>>();
};

// Minimal LSM-Tree interface (single-threaded).
//
// Semantics:
// - Keys and values are arbitrary byte sequences (user keys). Comparison of keys
//   is lexicographic over bytes.
// - Put/Delete calls are applied in the order they are invoked. Implementations
//   may assign internal sequence numbers to preserve this order.
// - Get returns the latest (most recently written) live value for the given user key
//   across the entire LSM (considering in-memory and on-disk state). If the latest
//   entry is a deletion tombstone or the key is absent, returns std::nullopt.
// - Concurrency: this interface is single-threaded; concurrent calls are not supported.
class ILSM {
 public:
  // Insert or overwrite the value for user_key. Subsequent Get should observe this
  // value unless a newer Delete/Put overrides it.
  virtual void Put(const UserKey& user_key, const Value& value) = 0;

  // Write a deletion tombstone for user_key. Subsequent Get should return std::nullopt
  // until a newer Put for the same key appears.
  virtual void Delete(const UserKey& user_key) = 0;

  // Lookup the latest live value for user_key. Returns std::nullopt if the key is absent
  // or its newest entry is a deletion tombstone.
  // If sequence_number is specified, returns the entry with the largest sequence_number <= given sequence_number
  virtual std::optional<Value> Get(const UserKey& user_key,
                                   uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const = 0;

  // Range scan: returns iterator over live key-value pairs in [start_key, end_key) range.
  // Keys are returned in ascending order. Tombstones are filtered out.
  // Only the latest version of each key is returned.
  //
  // Parameters:
  //   start_key: inclusive lower bound (std::nullopt means -infinity)
  //   end_key: exclusive upper bound (std::nullopt means +infinity)
  //   sequence_number: return only entries with sequence_number <= this value
  //                    (defaults to max = latest version)
  virtual std::shared_ptr<db::IStream<std::pair<UserKey, Value>>> Scan(
      const std::optional<UserKey>& start_key, const std::optional<UserKey>& end_key,
      uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const = 0;

  virtual void Flush() = 0;

  virtual uint64_t GetCurrentSequenceNumber() const = 0;

  // Pin the current history boundary. One pin protects all subsequent intermediate states,
  // including versions written after this call. Unpinned historical reads are not guaranteed.
  [[nodiscard]] virtual HistoryPin PinHistory() = 0;

  virtual ~ILSM() = default;
};

// Used for range queries and overlapping detection in leveled compaction.
struct SSTableMetadata {
  UserKey min_key;  // Smallest user key in this SSTable
  UserKey max_key;  // Largest user key in this SSTable
  uint64_t file_size = 0;
  uint64_t max_sequence_number = 0;

  // Returns true if this SSTable's key range overlaps with [start_key, end_key]
  bool Overlaps(const UserKey& start_key, const UserKey& end_key) const {
    return min_key <= end_key && max_key >= start_key;
  }
};

// Pluggable levels provider that owns and organizes SSTables per level.
// Supports insertion/erasure at arbitrary indices with index shifting.
// Levels provider stores opaque SSTable byte images per level/position and can
// reconstruct readers via an injected ISSTableFactory. This keeps serialization
// concerns in user code, not inside the provider.
class ILevelsProvider {
 public:
  virtual size_t NumLevels() const = 0;

  virtual size_t NumTables(size_t level_index) const = 0;

  virtual std::shared_ptr<const db::IFile> GetTableFile(size_t level_index, size_t table_index) const = 0;

  // Insert file at index (0..NumTables), shifting subsequent to the right.
  virtual void InsertTableFile(size_t level_index, size_t table_index, std::shared_ptr<const db::IFile> file,
                               SSTableMetadata metadata) = 0;

  // Erase table at given index, shifting subsequent indices to the left
  virtual void EraseTable(size_t level_index, size_t table_index) = 0;

  virtual const SSTableMetadata& GetTableMetadata(size_t level_index, size_t table_index) const = 0;

  virtual ~ILevelsProvider() = default;
};

// Both policies use overlapping L0 files and sorted, disjoint files on deeper levels.
struct LsmOptions {
  uint64_t memtable_bytes = 8ull * 1024 * 1024;
  // Trigger at l0_capacity * level_size_multiplier^level files. Must be >= 2.
  uint32_t l0_capacity = 2;
  // Target encoded entry bytes per output SSTable (excluding header/index overhead).
  // Never split versions of one user key, so one key's version chain may exceed the target.
  uint64_t max_sstable_size = 8ull * 1024 * 1024;
  // Must be >= 2.
  uint32_t level_size_multiplier = 2;
};

using GranularLsmOptions = LsmOptions;

// Compact a whole overflowing level together with the entire next level.
std::unique_ptr<ILSM> MakeLsm(const LsmOptions& options, std::shared_ptr<ILevelsProvider> levels_provider,
                              std::shared_ptr<ISSTableSerializer> sstable_factory);

// Compact one file together with its overlaps on the next level.
std::unique_ptr<ILSM> MakeGranularLsm(const GranularLsmOptions& options,
                                      std::shared_ptr<ILevelsProvider> levels_provider,
                                      std::shared_ptr<ISSTableSerializer> sstable_factory);

}  // namespace db::lsm
