# Optimistic Lock Location Prediction

## Prerequisites

* [Two-Phase Locking](../two_phase_locking/readme.md)

## Description

In 2PL, a transaction acquires locks as it runs, in key access order. This can cause
deadlocks: transactions `x = y` and `y = x` acquire keys in opposite orders, forcing the lock manager to find cycles
in the wait-for graph and abort transactions.

If all accessed keys were known in advance, deadlocks could be avoided entirely by acquiring every lock before
execution in a common order, such as ascending key order. The deterministic DBMS Calvin uses this approach.

Unfortunately, keys often depend on data. Consider a transaction that reads a secondary index entry and
updates the row it points to. The row to lock is known only after reading the index.

For such transactions, Calvin uses Optimistic Lock Location Prediction (OLLP):

* First, run the transaction in reconnaissance mode, without locks and without publishing changes. Record
  the keys it reads (read set) and writes (write set).
* Then lock all discovered keys in ascending order, comparing keys lexicographically as ordinary vectors.
  Acquire Write locks for keys in the write set and Read locks for all others. Lock each key once.
* Run the transaction again, this time under locks. If it accesses a key not found during reconnaissance,
  or writes a key protected only by a Read lock, the data has changed during reconnaissance, for example
  because an index pointer moved. Discard the changes, release the locks, and restart from reconnaissance.

**Note.** "Optimistic" refers only to predicting keys. OLLP protects the data with locks, just like 2PL.

## Example Transaction

The transaction body is a `Body` coroutine that accesses storage only through `IContext`:

```cpp
using namespace db::concurrency;

ollp::Body increment = [](ollp::IContext& context) -> db::coro::Task<void> {
  auto row = co_await context.Read(db::FromStr("index"));
  auto value = co_await context.Read(row.value());
  auto counter = std::stoll(db::ToStr(value.value()));
  co_await context.Write(row.value(), db::FromStr(std::to_string(counter + 1)));
};

db::coro::Task<void> Increment(ollp::Executor& executor) { co_await executor.Run(increment); }
```

The body runs at least twice, once during reconnaissance and once during execution. After every restart,
it runs once more in each mode.

The scheduler, `AsyncLockManager`, and `MemoryStorage` are the same as in 2PL:

```cpp
db::coro::Scheduler scheduler;
two_pl::AsyncLockManager locks(scheduler);
two_pl::MemoryStorage storage(scheduler, {
    {db::FromStr("index"), db::FromStr("row1")},
    {db::FromStr("row1"), db::FromStr("0")},
});
ollp::Executor executor(locks, storage);
scheduler.Spawn(Increment(executor));
scheduler.Spawn(Increment(executor));
scheduler.Run();
```

## Interface

Implement the methods of `Executor`:

* `Run(body)` runs the transaction and completes when it commits or the body throws an exception
  during execution.
* `GetStatistics()` returns cumulative counters: `committed` counts committed transactions, and `restarts`
  counts restarts caused by incorrect predictions.

Implement `IContext` for reconnaissance and execution in `db/concurrency/ollp/ollp.cpp`:

* `Read` sees the transaction's own writes; `Write` with `std::nullopt` deletes a key.
* Reconnaissance holds no locks, so none of its writes may reach `IStorage`.
* During execution, all writes must reach `IStorage` before locks are released. The simplest approach is
  to buffer changes locally and apply them at the end, avoiding any undo work on restart.

An exception during reconnaissance does not determine the transaction's outcome; think about why.
The prediction consists of the keys accessed before the exception. Execution under locks determines the outcome.
If the body throws during execution, abort the transaction: discard changes, release locks, and propagate the
exception from `Run`.

## Guarantees

* The transaction body is deterministic: if it reads the same values through `IContext`, it makes the same
  accesses to `IContext`.
* All transactions use the same `AsyncLockManager`.

## Tasks

1. Copy your `RWLock`, `LockManager`, and `AsyncLockManager` implementations from earlier assignments.
2. Implement an `IContext` that records read and write sets and sees the transaction's own writes.
3. Implement reconnaissance and acquire the predicted locks in ascending key order.
4. Implement execution with prediction checking and restart on a prediction miss.
5. Support exceptions from the transaction body and collect statistics.

## Differences from Real Systems

Calvin fixes transaction order in advance in the control plane using a separate sequencer. All replicas execute
transactions in that order. Since locks are acquired in a predetermined order, all replicas produce the same result.

Reconnaissance in Calvin is cheaper than in this assignment: it is a separate read query.
Here, reconnaissance runs the entire transaction body.

If the pointer read by a transaction changes faster than the transaction can complete, the transaction may restart
indefinitely. Think about workloads where OLLP performs poorly.

## References

* [Calvin: Fast Distributed Transactions for Partitioned Database Systems](https://dl.acm.org/doi/10.1145/2213836.2213838)
