#pragma once

#include <memory>
#include <optional>

#include "db/concurrency/2pl/async_lock_manager.h"
#include "db/concurrency/2pl/storage.h"
#include "db/coroutine/task.h"

namespace db::concurrency::two_pl {

class ITransaction {
 public:
  virtual ~ITransaction() = default;
  virtual coro::Task<std::optional<Value>> Read(Key key) = 0;
  virtual coro::Task<std::optional<Value>> ReadForUpdate(Key key) = 0;
  virtual coro::Task<void> Write(Key key, Value value) = 0;
  virtual coro::Task<void> Commit() = 0;
  virtual coro::Task<void> Abort() = 0;
};

// Finish with an awaited Commit or Abort before destruction. After any operation
// fails, the caller must await Abort; locks and undo entries remain until then.
std::unique_ptr<ITransaction> MakeTransaction(AsyncLockManager& locks, IStorage& storage);

}  // namespace db::concurrency::two_pl
