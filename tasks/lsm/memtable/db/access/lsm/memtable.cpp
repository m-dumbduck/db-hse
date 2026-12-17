#include "db/access/lsm/memtable.h"

#include <cstring>
#include <limits>
#include <map>

#include "db/common/macro.h"

namespace db::lsm {

namespace {

class MemTableStream : public IStream<std::pair<InternalKey, Value>> {
 public:
  MemTableStream(const std::map<InternalKey, Value>* map) : map_(map), it_(map->begin()) {
  }

  std::optional<std::pair<InternalKey, Value>> Next() {
    if (it_ == map_->end()) {
        return std::nullopt;
    }
    std::pair<InternalKey, Value> result = *it_;
    ++it_;
    return result;
  }
 private:
  const std::map<InternalKey, Value>* map_;
  std::map<InternalKey, Value>::const_iterator it_;
};


class MemTable : public IMemTable {
 public:
  MemTable() : memory_(0) {
  }

  void Add(uint64_t sequence_number, const UserKey& user_key, const Value& value) override {
    InternalKey internal_key = InternalKey{.user_key=user_key, .sequence_number=sequence_number, .type=ValueType::kValue};
    map_[internal_key] = value;
    memory_ += 8 + user_key.size() + value.size();
  }

  void Delete(uint64_t sequence_number, const UserKey& user_key) override {
    InternalKey internal_key = InternalKey{.user_key=user_key, .sequence_number=sequence_number, .type=ValueType::kDeletion};
    map_[internal_key] = {};
    memory_ += 8 + user_key.size();
  }

  GetKind Get(const UserKey& user_key, Value* out_value, uint64_t sequence_number = std::numeric_limits<uint64_t>::max()) const override {
    InternalKey internal_key = InternalKey{.user_key=user_key, .sequence_number=sequence_number, .type=ValueType::kValue};
    auto it = map_.lower_bound(internal_key);
    if (it == map_.end() || it->first.user_key != user_key) {
        out_value->clear();
        return GetKind::kNotFound;
    }
    if (it->first.type == ValueType::kDeletion) {
        out_value->clear();
        return GetKind::kDeletion;
    }
    *out_value = it->second;
    return GetKind::kFound;
  }

  std::shared_ptr<IStream<std::pair<InternalKey, Value>>> MakeScan() const override {
    return std::make_shared<MemTableStream>(&map_);
  }

  uint64_t ApproximateMemoryUsage() const override {
    return memory_;
  }

 private:
  uint64_t memory_;
  std::map<InternalKey, Value> map_;
};



}

std::shared_ptr<IMemTable> MakeMemTable() {
     return std::make_shared<MemTable>();
}
 
}  // namespace db::lsm
