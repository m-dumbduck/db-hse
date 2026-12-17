#include "db/access/lsm/memtable.h"

#include <cstring>
#include <limits>
#include <map>

#include "db/common/macro.h"

namespace db::lsm {

std::shared_ptr<IMemTable> MakeMemTable() { THROW_NOT_IMPLEMENTED; }

}  // namespace db::lsm
