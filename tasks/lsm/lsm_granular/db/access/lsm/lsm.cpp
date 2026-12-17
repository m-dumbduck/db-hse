#include "db/access/lsm/lsm.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include "db/access/lsm/compaction.h"
#include "db/access/lsm/memtable.h"
#include "db/access/lsm/sstable.h"
#include "db/common/macro.h"
#include "db/execution/merge.h"
#include "db/storage/memory_file.h"

namespace db::lsm {

namespace {


class LsmScanStream : public IStream<std::pair<UserKey, Value>> {
 public:
  LsmScanStream(std::shared_ptr<IMemTable> memtable, std::vector<std::shared_ptr<ISSTableReader>> readers, std::vector<std::shared_ptr<IStream<std::pair<InternalKey, Value>>>> streams, std::optional<UserKey> start_key, std::optional<UserKey> end_key, uint64_t sequence_number)
      : memtable_(std::move(memtable)), readers_(std::move(readers)), merger_(MakeMerger<std::pair<InternalKey, Value>>(streams)), start_key_(start_key), end_key_(end_key), sequence_number_(sequence_number) {
  }

  std::optional<std::pair<UserKey, Value>> Next() override {
    while (true) {
      auto next = merger_->Next();
      if (!next) {
        return std::nullopt;
      }
      auto& [key, value] = next.value();
      if (end_key_ && key.user_key >= end_key_.value()) {
        return std::nullopt;
      }
      if (start_key_ && key.user_key < start_key_.value() ||
            key.sequence_number > sequence_number_ ||
            last_key_ && last_key_.value() == key.user_key) {
        continue;
      }
      last_key_ = key.user_key;
      if (key.type == ValueType::kDeletion) {
        continue;
      }
      return std::pair<UserKey, Value>{key.user_key, std::move(value)};
    }
  }

 private:
  std::shared_ptr<IMemTable> memtable_;
  std::vector<std::shared_ptr<ISSTableReader>> readers_;
  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> merger_;
  std::optional<UserKey> start_key_;
  std::optional<UserKey> end_key_;
  uint64_t sequence_number_;
  std::optional<UserKey> last_key_;
};



class LSM : public ILSM {
 public:
  LSM(const LsmOptions& options, std::shared_ptr<ILevelsProvider> levels_provider, std::shared_ptr<ISSTableSerializer> sstable_factory, std::unique_ptr<ICompactionPicker> picker)
      : memtable_(MakeMemTable()), options_(options), levels_provider_(levels_provider), sstable_factory_(sstable_factory), picker_(std::move(picker)), compactor_(sstable_factory, options.max_sstable_size) {
      seq_num_ = 0;
      for (uint64_t level = 0; level < levels_provider_->NumLevels(); level++) {
        for (uint64_t table_index = 0; table_index < levels_provider_->NumTables(level); table_index++) {
          seq_num_ = std::max(seq_num_, levels_provider_->GetTableMetadata(level, table_index).max_sequence_number);
        }
      }
  }
  
  void Put(const UserKey& user_key, const Value& value) {
    if (memtable_->ApproximateMemoryUsage() + ApproximateElementMemory(user_key, value) >= options_.memtable_bytes) {
      Flush();
    }
    seq_num_++;
    memtable_->Add(seq_num_, user_key, value);
  }

  void Delete(const UserKey& user_key) {
    if (memtable_->ApproximateMemoryUsage() + ApproximateElementMemory(user_key) >= options_.memtable_bytes) {
      Flush();
    }
    seq_num_++;
    memtable_->Delete(seq_num_, user_key);
  }

  std::optional<Value> Get(const UserKey& user_key, uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const {
    Value value;
    IMemTable::GetKind memtable_getkind = memtable_->Get(user_key, &value, sequence_number);
    if (memtable_getkind == IMemTable::GetKind::kFound) {
      return value;
    }
    if (memtable_getkind == IMemTable::GetKind::kDeletion) {
      return std::nullopt;
    }
    for (uint64_t table_index = levels_provider_->NumTables(0); table_index > 0; table_index--) {
      if (!levels_provider_->GetTableMetadata(0, table_index - 1).Overlaps(user_key, user_key)) {
        continue;
      }
      auto reader = sstable_factory_->FromFile(levels_provider_->GetTableFile(0, table_index - 1));
      ISSTableReader::GetKind sstable_getkind = reader->Get(user_key, &value, sequence_number);
      if (sstable_getkind == ISSTableReader::GetKind::kFound) {
        return value;
      }
      if (sstable_getkind == ISSTableReader::GetKind::kDeletion) {
        return std::nullopt;
      }
    }
    for (uint64_t level = 1; level < levels_provider_->NumLevels(); level++) {
      for (uint64_t table_index = 0; table_index < levels_provider_->NumTables(level); table_index++) {
        if (!levels_provider_->GetTableMetadata(level, table_index).Overlaps(user_key, user_key)) {
          continue;
        }
        auto reader = sstable_factory_->FromFile(levels_provider_->GetTableFile(level, table_index));
        ISSTableReader::GetKind sstable_getkind = reader->Get(user_key, &value, sequence_number);
        if (sstable_getkind == ISSTableReader::GetKind::kFound) {
          return value;
        }
        if (sstable_getkind == ISSTableReader::GetKind::kDeletion) {
          return std::nullopt;
        }
      }
    }
    return std::nullopt;
  }

  std::shared_ptr<db::IStream<std::pair<UserKey, Value>>> Scan(
      const std::optional<UserKey>& start_key, const std::optional<UserKey>& end_key,
      uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const override {
    std::vector<std::shared_ptr<ISSTableReader>> readers;
    std::vector<std::shared_ptr<IStream<std::pair<InternalKey, Value>>>> streams;
    streams.push_back(memtable_->MakeScan());
    for (uint64_t level = 0; level < levels_provider_->NumLevels(); level++) {
      for (uint64_t table_index = 0; table_index < levels_provider_->NumTables(level); table_index++) {
        auto metadata = levels_provider_->GetTableMetadata(level, table_index);
        if (end_key && metadata.min_key >= end_key.value() || start_key && metadata.max_key < start_key.value()) {
          continue;
        }
        auto reader = sstable_factory_->FromFile(levels_provider_->GetTableFile(level, table_index));
        streams.push_back(reader->MakeScan());
        readers.push_back(std::move(reader));
      }
    }
    return std::make_shared<LsmScanStream>(memtable_, readers, streams, start_key, end_key, sequence_number);
  }

  void Flush() override {
    if (memtable_->ApproximateMemoryUsage() == 0) {
      return;
    }
    auto file = std::make_shared<MemoryFile>();
    auto builder = sstable_factory_->NewFileBuilder(file);
    auto drain = Drain(memtable_->MakeScan());
    for (const auto& [internal_key, value] : drain) {
      builder->Add(internal_key, value);
    }
    builder->Finish();
    SSTableMetadata metadata = {drain.front().first.user_key, drain.back().first.user_key, file->Size(), seq_num_};
    levels_provider_->InsertTableFile(0, levels_provider_->NumTables(0), file, metadata);
    memtable_ = MakeMemTable();
    Compact();
  }

  uint64_t GetCurrentSequenceNumber() const override {
    return seq_num_;
  }

  [[nodiscard]] HistoryPin PinHistory() override {
    return registry_.Pin(seq_num_);
  }

 private:
  std::shared_ptr<IMemTable> memtable_;
  LsmOptions options_;
  std::shared_ptr<ILevelsProvider> levels_provider_;
  std::shared_ptr<ISSTableSerializer> sstable_factory_;
  uint64_t seq_num_;
  HistoryRegistry registry_;
  std::shared_ptr<ICompactionPicker> picker_;
  Compactor compactor_;

  uint64_t ApproximateElementMemory(const UserKey& user_key, const Value& value = {}) {
    return 8 + user_key.size() + value.size();
  }

  void Compact() {
    while (true) {
      std::optional<CompactionPlan> optional_plan = picker_->Pick(*levels_provider_);
      if (!optional_plan) {
        break;
      }
      CompactionPlan plan = optional_plan.value();
      CompactionResult compaction_result = compactor_.Run(plan, GcContext{registry_.Oldest(seq_num_)});
      for (auto it = plan.inputs.rbegin(); it != plan.inputs.rend(); it++) {
        levels_provider_->EraseTable(it->level, it->index);
      }
      for (size_t i = 0; i < compaction_result.outputs.size(); i++) {
        auto [file, metadata] = compaction_result.outputs[i];
        levels_provider_->InsertTableFile(plan.target_level, plan.insert_position + i, file, metadata);
      }
    }
  }
};


}

std::unique_ptr<ILSM> MakeLsm(const LsmOptions& options, std::shared_ptr<ILevelsProvider> levels_provider,
                              std::shared_ptr<ISSTableSerializer> sstable_factory) {
  return std::make_unique<LSM>(options, levels_provider, sstable_factory, MakeLevelCompactionPicker(options));
}

std::unique_ptr<ILSM> MakeGranularLsm(const GranularLsmOptions& options,
                                      std::shared_ptr<ILevelsProvider> levels_provider,
                                      std::shared_ptr<ISSTableSerializer> sstable_factory) {
  return std::make_unique<LSM>(options, levels_provider, sstable_factory, MakeGranularCompactionPicker(options));
}

}  // namespace db::lsm
