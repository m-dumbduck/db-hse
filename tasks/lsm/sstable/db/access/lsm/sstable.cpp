#include "db/access/lsm/sstable.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "db/access/lsm/types.h"
#include "db/common/macro.h"

namespace db::lsm {
namespace {

class FileSSTableReader;

class SSTableStream : public IStream<std::pair<InternalKey, Value>> {
 public:
  SSTableStream(const FileSSTableReader* reader, uint64_t starting_index) : reader_(reader), index_(starting_index) {
  }
  std::optional<std::pair<InternalKey, Value>> Next() override;
 private:
  const FileSSTableReader* reader_;
  uint64_t index_;
};

class FileSSTableReader final : public ISSTableReader {
 private:
 public:
  explicit FileSSTableReader(std::shared_ptr<const db::IFile> file) : file_(std::move(file)) {
    std::vector<uint8_t> bytes = file_->Read(file_->Size() - sizeof(uint64_t), sizeof(uint64_t));
    n_values_ = BytesToInt(bytes.data(), sizeof(uint64_t));
  }

  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> MakeScan() const override {
    return std::make_shared<SSTableStream>(this, 0);
  }

  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> MakeScanFrom(const UserKey& start_key) const override {
    uint64_t index = LowerBound(InternalKey{.user_key=start_key, .sequence_number=std::numeric_limits<uint64_t>::max(), .type=ValueType::kValue});
    return std::make_shared<SSTableStream>(this, index);
  }

  GetKind Get(const UserKey& user_key, Value* out_value,
              uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const override {
    InternalKey internal_key = InternalKey{.user_key=user_key, .sequence_number=sequence_number, .type=ValueType::kValue};
    uint64_t index = LowerBound(internal_key);
    
    if (index == n_values_) {
        out_value->clear();
        return GetKind::kNotFound;
    }
    auto [found_internal_key, value] = GetByIndex(index);
    if (found_internal_key.user_key != user_key) {
        out_value->clear();
        return GetKind::kNotFound;
    }
    if (found_internal_key.type == ValueType::kDeletion) {
        out_value->clear();
        return GetKind::kDeletion;
    }
    *out_value = value;
    return GetKind::kFound;
  }

  uint64_t NValues() const {
    return n_values_;
  }

  std::pair<InternalKey, Value> GetByIndex(uint64_t index) const {
    uint64_t offset = GetOffset(index);
    std::vector<uint8_t> metadata_bytes = file_->Read(offset, sizeof(uint64_t) * 3 + sizeof(uint8_t));
    uint64_t sequence_number = BytesToInt(metadata_bytes.data(), sizeof(uint64_t));
    uint64_t user_key_size = BytesToInt(metadata_bytes.data() + sizeof(uint64_t), sizeof(uint64_t));
    uint64_t value_size = BytesToInt(metadata_bytes.data() + 2 * sizeof(uint64_t), sizeof(uint64_t));
    ValueType type = static_cast<ValueType>(BytesToInt(metadata_bytes.data() + 3 * sizeof(uint64_t), sizeof(uint8_t)));
    offset += sizeof(uint64_t) * 3 + sizeof(uint8_t);
    std::vector<uint8_t> vectors_bytes = file_->Read(offset, user_key_size + value_size);
    return {InternalKey{
      .user_key={vectors_bytes.begin(), vectors_bytes.begin() + user_key_size}, .sequence_number=sequence_number, .type=type},
      {vectors_bytes.begin() + user_key_size, vectors_bytes.begin() + user_key_size + value_size}
    };
  }

 private:
  std::shared_ptr<const db::IFile> file_;
  uint64_t n_values_;

  uint64_t LowerBound(const InternalKey& key) const {
    uint64_t left = 0;
    uint64_t right = n_values_;
    while (left < right) {
      uint64_t mid = (left + right) / 2;
      if (GetByIndex(mid).first < key) {
        left = mid + 1;
      } else {
        right = mid;
      }
    }
    return left;
  }

  uint64_t BytesToInt(const uint8_t* vec, uint64_t size) const {
    uint64_t integer;
    memcpy(&integer, vec, size);
    return integer;
  }

  uint64_t GetOffset(uint64_t index) const {
    std::vector<uint8_t> bytes = file_->Read(file_->Size() - sizeof(uint64_t) * (n_values_ - index + 1), sizeof(uint64_t));
    return BytesToInt(bytes.data(), sizeof(uint64_t));
  }
};


std::optional<std::pair<InternalKey, Value>> SSTableStream::Next() {
  if (index_ == reader_->NValues()) {
      return std::nullopt;
  }
  std::pair<InternalKey, Value> result = reader_->GetByIndex(index_);
  index_++;
  return result;
}

class FileSSTableBuilder final : public ISSTableBuilder {
 public:
  explicit FileSSTableBuilder(std::shared_ptr<db::IFile> file) : offset_(0), file_(std::move(file)) {}

  void Add(const InternalKey& k, const Value& v) override {
    offsets_.push_back(offset_);
    uint64_t user_key_size = k.user_key.size();
    uint64_t value_size = v.size();
    std::vector<uint8_t> bytes(3 * sizeof(uint64_t) + sizeof(uint8_t) + user_key_size + value_size);
    memcpy(bytes.data(), &k.sequence_number, sizeof(uint64_t));
    memcpy(bytes.data() + 1 * sizeof(uint64_t), &user_key_size, sizeof(uint64_t));
    memcpy(bytes.data() + 2 * sizeof(uint64_t), &value_size, sizeof(uint64_t));
    memcpy(bytes.data() + 3 * sizeof(uint64_t), &k.type, sizeof(uint8_t));
    memcpy(bytes.data() + 3 * sizeof(uint64_t) + sizeof(uint8_t), k.user_key.data(), user_key_size);
    if (v.size() > 0) {
      memcpy(bytes.data() + 3 * sizeof(uint64_t) + sizeof(uint8_t) + user_key_size, v.data(), value_size);
    }
    file_->Write(offset_, bytes.data(), 3 * sizeof(uint64_t) + sizeof(uint8_t) + user_key_size + value_size);
    offset_ += 3 * sizeof(uint64_t) + sizeof(uint8_t) + user_key_size + value_size;
  }

  void Finish() override {
    for (uint64_t offset : offsets_) {
      StoreInt(offset, sizeof(offset));
    }
    StoreInt(offsets_.size(), sizeof(offsets_.size()));
  }

 private:
  uint64_t offset_;
  std::vector<uint64_t> offsets_;
  std::shared_ptr<db::IFile> file_;

  void StoreVector(const std::vector<uint8_t>& vec) {
    uint64_t vec_size = vec.size();
    
    offset_ += sizeof(vec_size);
    file_->Write(offset_, vec.data(), vec_size);
    offset_ += vec_size;
  }

  void StoreInt(uint64_t num, uint64_t size) {
    file_->Write(offset_, reinterpret_cast<uint8_t*>(&num), size);
    offset_ += size;
  }
};

class SSTableFactory final : public ISSTableSerializer {
 public:
  std::shared_ptr<ISSTableReader> FromFile(const std::shared_ptr<const db::IFile>& file) const override {
    return std::make_shared<FileSSTableReader>(file);
  }
  std::unique_ptr<ISSTableBuilder> NewFileBuilder(const std::shared_ptr<db::IFile>& file) const override {
    return std::make_unique<FileSSTableBuilder>(file);
  }
};

}  // namespace

std::shared_ptr<ISSTableSerializer> MakeSSTableFileFactory() { return std::make_shared<SSTableFactory>(); }

}  // namespace db::lsm
