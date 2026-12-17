#include "db/access/indexed_table.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "db/common/macro.h"
#include "db/types/bitmask.h"
#include "db/types/datum.h"

namespace db {

Tuple MakeIndexTuple(const Tuple& tuple, const TupleId& tuple_id, const std::vector<size_t>& key_positions) {
  Tuple projected_tuple = ProjectTuple(tuple, key_positions);
  projected_tuple.values.push_back(DatumStoreString(TupleIdToString(tuple_id)));
  std::vector<uint8_t> bytes = projected_tuple.is_null.Bytes();
  bytes.resize((key_positions.size() + 7 + 1) / 8);
  projected_tuple.is_null = Bitmask(std::move(bytes));
  return projected_tuple;
}

namespace {

struct RuntimeIndex {
  std::vector<size_t> key_positions;
  std::shared_ptr<IBTree> btree;
  std::shared_ptr<TupleComparator> comparator;
};


class IndexedTableScan : public IStream<std::pair<TupleId, Tuple>> {
 public:
  IndexedTableScan(std::shared_ptr<IStream<Tuple>> stream, std::optional<Tuple> end_tuple, std::shared_ptr<TupleComparator> comparator, std::shared_ptr<ITable> table, bool is_backward, bool bounded, uint32_t keys_num)
      : stream_(stream), comparator_(comparator), table_(table), end_tuple_(end_tuple), stopped_(false), is_backward_(is_backward), bounded_(bounded), keys_num_(keys_num) {
  }
  std::optional<std::pair<TupleId, Tuple>> Next() {
    if (stopped_) {
      return std::nullopt;
    }
    std::optional<Tuple> next = stream_->Next();
    if (
        !next || 
        (
          end_tuple_
          &&
          (
            comparator_->Compare(next.value(), end_tuple_.value()) == std::strong_ordering::equal
            ||
            !is_backward_ && comparator_->Compare(end_tuple_.value(), next.value()) == std::strong_ordering::less
            ||
            is_backward_ && comparator_->Compare(next.value(), end_tuple_.value()) == std::strong_ordering::less
          )
        )
    ) {
      stopped_ = true;
      return std::nullopt;
    }
    TupleId tuple_id = TupleIdFromString(DatumLoadString(next.value().values.back()));
    std::optional<Tuple> tuple = table_->LoadTuple(tuple_id);
    if (!tuple || (bounded_ && HasNulls(next.value()))) {
      return Next();
    }
    return std::pair<TupleId, Tuple>{tuple_id, tuple.value()};
  }

 private:
  std::shared_ptr<IStream<Tuple>> stream_;
  std::shared_ptr<TupleComparator> comparator_;
  std::shared_ptr<ITable> table_;
  std::optional<Tuple> end_tuple_;
  bool stopped_;
  bool is_backward_;
  bool bounded_;
  uint32_t keys_num_;

  bool HasNulls(const Tuple& tuple) {
    for (uint32_t i = 0; i < keys_num_; i++) {
      if (tuple.is_null.Get(i)) {
        return true;
      }
    }
    return false;
  }
};

}  // namespace

class IndexedTableImpl : public IIndexedTable {
 public:
  explicit IndexedTableImpl(std::shared_ptr<ITable> table) : table_(std::move(table)) {}

  TupleId AppendTuple(const Tuple& tuple) override {
    TupleId id = table_->AppendTuple(tuple);
    AppendTupleToIndex(tuple, id);
    return id;
  }

  void DeleteTuple(const TupleId& id) override {
    std::optional<Tuple> tuple = table_->LoadTuple(id);
    if (!tuple) {
      throw std::runtime_error("no such tuple");
    }
    RemoveTupleFromIndex(tuple.value(), id);
    table_->DeleteTuple(id);
  }

  TupleId UpdateTuple(const TupleId& id, const Tuple& tuple) override {
    std::optional<Tuple> old_tuple = table_->LoadTuple(id);
    TupleId new_id = table_->UpdateTuple(id, tuple);
    RemoveTupleFromIndex(old_tuple.value(), id);
    AppendTupleToIndex(tuple, new_id);
    return new_id;
  }

  std::optional<Tuple> LoadTuple(const TupleId& id) const override { return table_->LoadTuple(id); }

  void Vacuum() override { table_->Vacuum(); }

  void VacuumFull() override {
    ClearIndexes();
    table_->VacuumFull();
    auto scan = table_->MakeScan();
    while (true) {
      std::optional<std::pair<TupleId, Tuple>> item = scan->Next();
      if (!item) {
        break;
      }
      AppendTupleToIndex(item.value().second, item.value().first);
    }
  }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeScan() const override { return table_->MakeScan(); }

  void AddIndex(const std::string& name, std::vector<size_t> key_positions, std::shared_ptr<IBTree> index,
                std::shared_ptr<TupleComparator> comparator) override {
    indexes_.emplace(name, RuntimeIndex{.key_positions = std::move(key_positions),
                                        .btree = std::move(index),
                                        .comparator = std::move(comparator)});
  }

  void RemoveIndex(const std::string& name) override { indexes_.erase(name); }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexForwardScan(
      const std::string& index_name, std::optional<Tuple> lower_key_bound,
      std::optional<Tuple> upper_key_bound) const override {
    RuntimeIndex index = indexes_.at(index_name);
    if (lower_key_bound) {
      lower_key_bound = MakeIndexTuple(lower_key_bound.value(), TupleIdFromString(""), index.key_positions);
    }
    if (upper_key_bound) {
      upper_key_bound = MakeIndexTuple(upper_key_bound.value(), TupleIdFromString("\255\255\255\255\255\255\255\255"), index.key_positions);
    }
    auto forward_scan = index.btree->MakeForwardScan(lower_key_bound);
    return std::make_shared<IndexedTableScan>(forward_scan, upper_key_bound, index.comparator, table_, false, lower_key_bound || upper_key_bound, index.key_positions.size());
  }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexBackwardScan(
      const std::string& index_name, std::optional<Tuple> upper_key_bound,
      std::optional<Tuple> lower_key_bound) const override {
    RuntimeIndex index = indexes_.at(index_name);
    if (upper_key_bound) {
      upper_key_bound = MakeIndexTuple(upper_key_bound.value(), TupleIdFromString("\255\255\255\255\255\255\255\255"), index.key_positions);
    }
    if (lower_key_bound) {
      lower_key_bound = MakeIndexTuple(lower_key_bound.value(), TupleIdFromString(""), index.key_positions);
    }
    auto backward_scan = index.btree->MakeBackwardScan(upper_key_bound);
    return std::make_shared<IndexedTableScan>(backward_scan, lower_key_bound, index.comparator, table_, true, lower_key_bound || upper_key_bound, index.key_positions.size());
  }

 private:
  std::shared_ptr<ITable> table_;
  std::map<std::string, RuntimeIndex> indexes_;

  void AppendTupleToIndex(Tuple tuple, TupleId id) {
    for (auto [name, index] : indexes_) {
      index.btree->Insert(MakeIndexTuple(tuple, id, index.key_positions));
    }
  }

  void RemoveTupleFromIndex(Tuple tuple, TupleId id) {
    for (auto [name, index] : indexes_) {
      index.btree->Remove(MakeIndexTuple(tuple, id, index.key_positions));
    }
  }

  void ClearIndexes() {
    for (auto [name, index] : indexes_) {
      index.btree->Clear();
    }
  }
};

std::shared_ptr<IIndexedTable> MakeIndexedTable(std::shared_ptr<ITable> table) {
  return std::make_shared<IndexedTableImpl>(std::move(table));
}

}  // namespace db
