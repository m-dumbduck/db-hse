#include "db/access/lsm/compaction.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "db/common/macro.h"
#include "db/execution/merge.h"
#include "db/storage/memory_file.h"

namespace db::lsm {

namespace {


class GranularCompactionPicker : public ICompactionPicker {
 public:
  GranularCompactionPicker(const LsmOptions& options) : options_(options) {
  }

  std::optional<CompactionPlan> Pick(const ILevelsProvider& levels) override {
    uint64_t capacity = options_.l0_capacity;
    for (uint64_t level = 0; level < levels.NumLevels(); level++) {
      if (levels.NumTables(level) >= capacity) {
        return MakePlan(levels, level);
      }
      capacity *= options_.level_size_multiplier;
    }
    return std::nullopt;
  }

 private:
  CompactionPlan MakePlan(const ILevelsProvider& levels, uint64_t level) const {
    CompactionPlan plan;
    plan.target_level = level + 1;
    bool found_insert_position = false;
    SSTableMetadata metadata = levels.GetTableMetadata(level, 0);
    plan.insert_position = 0;
    plan.inputs.push_back(CompactionInput{level, 0, levels.GetTableFile(level, 0), metadata});
    for (uint64_t i = 0; i < levels.NumTables(plan.target_level); i++) {
      if (!found_insert_position && i > 0 && metadata.min_key > levels.GetTableMetadata(plan.target_level, i - 1).max_key && metadata.min_key <= levels.GetTableMetadata(plan.target_level, i).max_key) {
        plan.insert_position = i;
        found_insert_position = true;
      }
      if (levels.GetTableMetadata(plan.target_level, i).Overlaps(metadata.min_key, metadata.max_key)) {
        plan.inputs.push_back(CompactionInput{plan.target_level, i, levels.GetTableFile(plan.target_level, i), levels.GetTableMetadata(plan.target_level, i)});
      }
    }
    if (levels.NumTables(plan.target_level) == 0 || levels.GetTableMetadata(plan.target_level, levels.NumTables(plan.target_level) - 1).max_key < metadata.min_key) {
      plan.insert_position = levels.NumTables(plan.target_level);
    }
    plan.drop_tombstones = true;
    for (uint64_t l = level + 2; l < levels.NumLevels(); l++) {
      if (levels.NumTables(l) > 0) {
        plan.drop_tombstones = false;
        break;
      }
    }
    return plan;
  }

  LsmOptions options_;
};


class LevelCompactionPicker : public ICompactionPicker {
 public:
  LevelCompactionPicker(const LsmOptions& options) : options_(options) {
  }

  std::optional<CompactionPlan> Pick(const ILevelsProvider& levels) override {
    uint64_t capacity = options_.l0_capacity;
    for (uint64_t level = 0; level < levels.NumLevels(); level++) {
      if (levels.NumTables(level) >= capacity) {
        return MakePlan(levels, level);
      }
      capacity *= options_.level_size_multiplier;
    }
    return std::nullopt;
  }

 private:
  CompactionPlan MakePlan(const ILevelsProvider& levels, uint64_t level) const {
    CompactionPlan plan;
    plan.target_level = level + 1;
    plan.insert_position = 0;
    for (uint64_t l = level; l <= level + 1 && l < levels.NumLevels(); l++) {
      for (uint64_t i = 0; i < levels.NumTables(l); i++) {
        plan.inputs.push_back(CompactionInput{l, i, levels.GetTableFile(l, i), levels.GetTableMetadata(l, i)});
      }
    }
    plan.drop_tombstones = true;
    for (uint64_t l = level + 2; l < levels.NumLevels(); l++) {
      if (levels.NumTables(l) > 0) {
        plan.drop_tombstones = false;
        break;
      }
    }
    return plan;
  }

  LsmOptions options_;
};


class OutputWriter {
 public:
  OutputWriter(std::shared_ptr<ISSTableSerializer> serializer, uint64_t max_size) : serializer_(std::move(serializer)), max_size_(max_size) {
  }

  void Add(const InternalKey& key, const Value& value) {
    if (builder_ && metadata_.max_key != key.user_key && bytes_ >= max_size_) {
      Close();
    }
    if (!builder_) {
      Open(key.user_key);
    }
    builder_->Add(key, value);
    metadata_.max_key = key.user_key;
    metadata_.max_sequence_number = std::max(metadata_.max_sequence_number, key.sequence_number);
    bytes_ += sizeof(key.sequence_number) + sizeof(key.type) + 2 * sizeof(uint64_t) + key.user_key.size() + value.size();
  }

  CompactionResult Finish() {
    if (builder_) {
      Close();
    }
    return results_;
  }

 private:
  void Open(const UserKey& first_key) {
    file_ = std::make_shared<MemoryFile>();
    builder_ = serializer_->NewFileBuilder(file_);
    metadata_ = SSTableMetadata{};
    metadata_.min_key = first_key;
    bytes_ = 0;
  }

  void Close()  {
    builder_->Finish();
    builder_ = nullptr;
    metadata_.file_size = file_->Size();
    results_.outputs.push_back(CompactionOutput{file_, metadata_});
    file_ = nullptr;
  }

  std::shared_ptr<ISSTableSerializer> serializer_;
  uint64_t max_size_;
  std::shared_ptr<MemoryFile> file_;
  std::unique_ptr<ISSTableBuilder> builder_;
  SSTableMetadata metadata_;
  uint64_t bytes_ = 0;
  CompactionResult results_;
};


}

std::unique_ptr<ICompactionPicker> MakeLevelCompactionPicker(const LsmOptions& options) {
  return std::make_unique<LevelCompactionPicker>(options);
}

std::unique_ptr<ICompactionPicker> MakeGranularCompactionPicker(const LsmOptions& options) {
  return std::make_unique<GranularCompactionPicker>(options);
}

Compactor::Compactor(std::shared_ptr<ISSTableSerializer> serializer, uint64_t max_sstable_size)
    : serializer_(std::move(serializer)), max_sstable_size_(max_sstable_size) {
}

CompactionResult Compactor::Run(const CompactionPlan& plan, const GcContext& gc) const {
  std::vector<std::shared_ptr<ISSTableReader>> readers;
  std::vector<std::shared_ptr<IStream<std::pair<InternalKey, Value>>>> streams;
  for (const auto& input : plan.inputs) {
    readers.push_back(serializer_->FromFile(input.file));
    streams.push_back(readers.back()->MakeScan());
  }
  auto merger = MakeMerger<std::pair<InternalKey, Value>>(streams);

  OutputWriter writer(serializer_, max_sstable_size_);
  std::optional<UserKey> current_key;
  bool anchor_used = false;
  while (true) {
    auto next = merger->Next();
    if (!next) {
      break;
    }
    auto& [key, value] = next.value();
    if (!current_key || current_key.value() != key.user_key) {
      current_key = key.user_key;
      anchor_used = false;
    }
    if (key.sequence_number > gc.oldest_sequence_number) {
      writer.Add(key, value);
      continue;
    }
    if (anchor_used) {
      continue;;
    }
    anchor_used = true;
    if (key.type == ValueType::kDeletion && plan.drop_tombstones) {
      continue;
    }
    writer.Add(key, value);
  }
  return writer.Finish();
}

}  // namespace db::lsm
