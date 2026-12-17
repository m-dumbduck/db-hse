# Two-Phase Locking

## Prerequisites

* [Lock Manager](../lock_manager/readme.md)

## Task

Implement transactions over a key-value store using Strong Strict 2PL, also known as Rigorous 2PL.

## AsyncLockManager

`AsyncLockManager` connects the synchronous `LockManager` to coroutines:

* `Begin()` generates a new unique `uint64_t` ID and registers the transaction.
* `Acquire()` requests a lock. On `kAcquired`, the operation completes; on `kWait`, the coroutine
  is suspended until the lock is granted; on `kAborted`, it throws `Deadlock`.
  Waiting must neither block the thread nor repeatedly poll `LockManager`.
* `End()` calls `LockManager::EndTransaction` and queues only the coroutines whose transaction IDs
  are returned. They resume the next time the scheduler runs.
* `ActiveCount()` returns the number of transactions that have begun but not ended;
  `WaitingCount()` returns the number still waiting for a lock.
* `GetStatistics()` returns cumulative counters: `requests` counts requests to `LockManager`,
  `waits` counts `kWait` responses, and `deadlocks` counts `kAborted` responses.
  Waking a coroutine does not count as a new request.

## Example Transaction

```cpp
using namespace db::concurrency::two_pl;

db::coro::Task<void> Transfer(AsyncLockManager& locks, IStorage& storage) {
  auto tx = MakeTransaction(locks, storage);
  std::exception_ptr error;
  try {
    auto a = co_await tx->ReadForUpdate(db::FromStr("a"));
    auto b = co_await tx->ReadForUpdate(db::FromStr("b"));
    auto balance_a = std::stoll(db::ToStr(a.value()));
    auto balance_b = std::stoll(db::ToStr(b.value()));
    co_await tx->Write(db::FromStr("a"), db::FromStr(std::to_string(balance_a - 1)));
    co_await tx->Write(db::FromStr("b"), db::FromStr(std::to_string(balance_b + 1)));
    co_await tx->Commit();
    co_return;
  } catch (...) {
    error = std::current_exception();
  }
  co_await tx->Abort();
  std::rethrow_exception(error);
}
```

If a read or write fails, for example because of a deadlock, the exception handler must call `Abort` and rethrow the exception.
If `Abort` itself cannot complete, for example because of a disk failure, the process may and should terminate.

During `Abort`, undo your writes. Release locks only after all undo operations have completed.

Before starting, study `db/coroutine/`, which contains coroutine primitives.

## Scheduler and Tests

```cpp
db::coro::Scheduler scheduler;
AsyncLockManager locks(scheduler);
MemoryStorage storage(scheduler, {
    {db::FromStr("a"), db::FromStr("100")},
    {db::FromStr("b"), db::FromStr("100")},
});
scheduler.Spawn(Transfer(locks, storage));
scheduler.Spawn(Transfer(locks, storage));
scheduler.Run();
```

* `RunOne()` runs one ready coroutine until its next yield.
* `RunUntilIdle() / Run()` runs ready coroutines until none remain.

All accesses to the scheduler, events, lock manager, and storage occur on one thread.
Calls to `Run*` must not be nested.
All tasks must finish before the objects they use are destroyed.
Each `Task` is passed to `Spawn` or `co_await` exactly once.
