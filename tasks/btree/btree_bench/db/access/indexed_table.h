#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "db/access/btree/btree.h"
#include "db/access/table.h"
#include "db/common/comparator.h"
#include "db/common/stream.h"
#include "db/types/tuple.h"

namespace db {

// A table decorated with secondary B-tree indexes: every mutation keeps the indexes in sync with
// the underlying storage, and index scans let callers resolve rows through an
// index instead of a full scan.
class IIndexedTable : public ITable {
 public:
  // key_positions[i] is the position in the underlying table's schema of the i-th key column of the
  // index's schema
  virtual void AddIndex(const std::string& index_name, std::vector<size_t> key_positions, std::shared_ptr<IBTree> index,
                        std::shared_ptr<TupleComparator> comparator) = 0;
  virtual void RemoveIndex(const std::string& index_name) = 0;

  virtual std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexForwardScan(
      const std::string& index_name, std::optional<Tuple> lower_key_bound,
      std::optional<Tuple> upper_key_bound = std::nullopt) const = 0;
  virtual std::shared_ptr<IStream<std::pair<TupleId, Tuple>>> MakeIndexBackwardScan(
      const std::string& index_name, std::optional<Tuple> upper_key_bound,
      std::optional<Tuple> lower_key_bound = std::nullopt) const = 0;
};

std::shared_ptr<IIndexedTable> MakeIndexedTable(std::shared_ptr<ITable> table);

// Projects `tuple` onto the key columns of an index (in `key_positions` order), appending the
// TupleId (encoded as a string datum) as a trailing column.
Tuple MakeIndexTuple(const Tuple& tuple, const TupleId& tuple_id, const std::vector<size_t>& key_positions);

}  // namespace db
