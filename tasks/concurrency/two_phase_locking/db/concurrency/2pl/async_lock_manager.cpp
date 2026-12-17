#include "db/concurrency/2pl/async_lock_manager.h"

#include "db/common/macro.h"

namespace db::concurrency::two_pl {

TransactionId AsyncLockManager::Begin() {
  active_transactions_++;
  TransactionId tx_id = transaction_counter_++;
  lock_manager_.StartTransaction(tx_id);
  return tx_id;
}

coro::Task<void> AsyncLockManager::Acquire(TransactionId transaction, Key key, LockType type) {
  statistics_.requests++;
  auto response = lock_manager_.RequestLock(key, transaction, type);
  if (response == LockManager::Response::kAborted) {
    statistics_.deadlocks++;
    throw Deadlock();
  }
  if (response == LockManager::Response::kWait) {
    statistics_.waits++;
    waiting_.emplace(transaction, coro::Event{scheduler_});
    co_await waiting_.at(transaction).Wait();
  }
  co_return;
}

void AsyncLockManager::End(TransactionId transaction) {
  active_transactions_--;
  auto granted = lock_manager_.EndTransaction(transaction);
  for (auto tx_id : granted) {
    waiting_.at(tx_id).Set();
    waiting_.erase(tx_id);
  }
}

AsyncLockManager::Statistics AsyncLockManager::GetStatistics() const {
  return statistics_;
}

size_t AsyncLockManager::WaitingCount() const {
  return waiting_.size();
}

size_t AsyncLockManager::ActiveCount() const {
  return active_transactions_;
}

}  // namespace db::concurrency::two_pl
