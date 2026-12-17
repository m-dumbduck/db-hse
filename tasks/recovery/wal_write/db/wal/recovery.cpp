#include <algorithm>
#include <set>
#include <stdexcept>

#include "db/wal/database.h"

namespace db {

namespace {

Lsn GetLsn(const LogRecord& record) {
  return std::visit([](const auto& specific_record) { return specific_record.lsn; }, record);
}

}  // namespace

void Database::Recover() {
  // Recovery is implemented in the wal_recovery task.
}

}  // namespace db
