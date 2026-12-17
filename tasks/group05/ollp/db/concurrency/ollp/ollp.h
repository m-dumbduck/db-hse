#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <set>

#include "db/concurrency/2pl/async_lock_manager.h"
#include "db/concurrency/2pl/storage.h"
#include "db/coroutine/task.h"

namespace db::concurrency::ollp {

using two_pl::AsyncLockManager;
using two_pl::IStorage;
using two_pl::Key;
using two_pl::TransactionId;
using two_pl::Value;

// What a transaction body may do. The same body runs once as reconnaissance and
// then under locks, so it must depend only on the values it reads.
class IContext {
 public:
  virtual ~IContext() = default;
  virtual coro::Task<std::optional<Value>> Read(Key key) = 0;
  virtual coro::Task<void> Write(Key key, std::optional<Value> value) = 0;
};

using Body = std::function<coro::Task<void>(IContext&)>;

struct AccessSet {
  std::set<Key> reads;
  std::set<Key> writes;
};

class Executor {
 public:
  Executor(AsyncLockManager& locks, IStorage& storage) : locks_(locks), storage_(storage) {}

  // Runs the body to completion with Optimistic Lock Location Prediction:
  // reconnaissance without locks, locks for the predicted set in key order,
  // execution that restarts when it touches a key outside the prediction.
  // An exception from the body releases the locks, discards the writes and propagates.
  coro::Task<void> Run(Body body);

  struct Statistics {
    size_t committed = 0;
    size_t restarts = 0;
  };

  Statistics GetStatistics() const;

 private:
  AsyncLockManager& locks_;
  IStorage& storage_;
};

}  // namespace db::concurrency::ollp
