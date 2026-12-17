#include "db/concurrency/2pl/transaction.h"

#include <cassert>
#include <set>
#include <utility>
#include <vector>

#include "db/common/macro.h"

namespace db::concurrency::two_pl {

std::unique_ptr<ITransaction> MakeTransaction(AsyncLockManager& locks, IStorage& storage) { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency::two_pl
