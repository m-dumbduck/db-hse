#include "db/concurrency/2pl/async_lock_manager.h"

#include "db/common/macro.h"

namespace db::concurrency::two_pl {

TransactionId AsyncLockManager::Begin() { THROW_NOT_IMPLEMENTED; }

coro::Task<void> AsyncLockManager::Acquire(TransactionId transaction, Key key, LockType type) {
  THROW_NOT_IMPLEMENTED;
  co_return;
}

void AsyncLockManager::End(TransactionId transaction) { THROW_NOT_IMPLEMENTED; }

AsyncLockManager::Statistics AsyncLockManager::GetStatistics() const { THROW_NOT_IMPLEMENTED; }

size_t AsyncLockManager::WaitingCount() const { THROW_NOT_IMPLEMENTED; }

size_t AsyncLockManager::ActiveCount() const { THROW_NOT_IMPLEMENTED; }

}  // namespace db::concurrency::two_pl
