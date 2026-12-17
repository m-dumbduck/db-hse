#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <unordered_map>

#include "db/concurrency/lock/lock_manager.h"
#include "db/coroutine/event.h"

namespace db::concurrency::two_pl {

using TransactionId = LockManager::TransactionId;
using Key = LockManager::ElementId;
using Value = std::vector<uint8_t>;
using LockType = LockManager::Type;

class Deadlock : public std::runtime_error {
 public:
  Deadlock() : std::runtime_error("transaction must be aborted to resolve a deadlock") {}
};

class AsyncLockManager {
 public:
  explicit AsyncLockManager(coro::Scheduler& scheduler) : scheduler_(scheduler) {}

  TransactionId Begin();
  coro::Task<void> Acquire(TransactionId transaction, Key key, LockType type);
  void End(TransactionId transaction);

  struct Statistics {
    size_t requests = 0;
    size_t waits = 0;
    size_t deadlocks = 0;
  };

  Statistics GetStatistics() const;
  size_t WaitingCount() const;
  size_t ActiveCount() const;

 private:
  coro::Scheduler& scheduler_;
};

}  // namespace db::concurrency::two_pl
