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
  THROW_NOT_IMPLEMENTED;
}

namespace {

struct RuntimeIndex {
  std::vector<size_t> key_positions;
  std::shared_ptr<IBTree> btree;
  std::shared_ptr<TupleComparator> comparator;
};

}  // namespace

class IndexedTableImpl : public IIndexedTable {
 public:
  explicit IndexedTableImpl(std::shared_ptr<ITable> table) : table_(std::move(table)) {}

  TupleId AppendTuple(const Tuple& tuple) override { THROW_NOT_IMPLEMENTED; }

  void DeleteTuple(const TupleId& id) override { THROW_NOT_IMPLEMENTED; }

  TupleId UpdateTuple(const TupleId& id, const Tuple& tuple) override { THROW_NOT_IMPLEMENTED; }

  std::optional<Tuple> LoadTuple(const TupleId& id) const override { return table_->LoadTuple(id); }

  void Vacuum() override { table_->Vacuum(); }

  void VacuumFull() override { THROW_NOT_IMPLEMENTED; }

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
    THROW_NOT_IMPLEMENTED;
  }

  std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexBackwardScan(
      const std::string& index_name, std::optional<Tuple> upper_key_bound,
      std::optional<Tuple> lower_key_bound) const override {
    THROW_NOT_IMPLEMENTED;
  }

 private:
  std::shared_ptr<ITable> table_;
  std::map<std::string, RuntimeIndex> indexes_;
};

std::shared_ptr<IIndexedTable> MakeIndexedTable(std::shared_ptr<ITable> table) {
  return std::make_shared<IndexedTableImpl>(std::move(table));
}

}  // namespace db
