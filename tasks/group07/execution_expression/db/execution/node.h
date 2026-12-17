#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "db/common/stream.h"
#include "db/plan/node.h"
#include "db/types/tuple.h"

namespace db {
class IIndexedTable;
}  // namespace db

namespace db::exec {

struct TableSource {
  NamedSchema schema;
  std::shared_ptr<IIndexedTable> table;
};

using IdToTable = std::map<TableId, TableSource>;

std::shared_ptr<IStream<Tuple>> CreateStream(std::shared_ptr<plan::Node> node, const IdToTable& id_to_table);

}  // namespace db::exec
