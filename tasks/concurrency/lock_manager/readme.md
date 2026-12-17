# Lock Manager

## Description

In this assignment, implement a lock manager that tracks transactions and the items they lock.

## Motivation

Consider two transactions, one performing `x = y` and the other `y = x`. Together, they perform the operation sequences `Read(x)`, `Write(y)` and `Read(y)`, `Write(x)`. Acquiring locks may lead to a deadlock. The lock manager must detect deadlocks and abort transactions so that progress can continue.

## Implementation

Maintain all locks and any auxiliary data structures you need.

Before making a transaction wait for a lock, check whether that wait would cause a deadlock. Build a wait-for graph and look for cycles. For this assignment, rebuilding the graph on every request is allowed.

## Aborting a Transaction

When a deadlock occurs, abort a transaction. Use this rule: if a lock request by transaction `X` causes a deadlock, abort `X` by returning `Response::kAborted` from `RequestLock`.

**Note.** It is sufficient to look for cycles involving `X`.

Aborting a transaction must not immediately release all its locks. For example, if it acquired Write locks and changed the system state, it must be allowed to restore the original state first.

The lock manager must therefore retain an aborted transaction's locks. After rollback, the transaction itself must call `EndTransaction`.
That method releases all its locks and returns the IDs of transactions that acquired locks as a result.
`LockManager` has no separate method to release a single key.

## Guarantees

* A transaction requesting a lock is guaranteed not to hold either a Read or a Write lock on that item already.
* A transaction calling `RequestLock` or `EndTransaction` is guaranteed to have called `StartTransaction` and not yet called `EndTransaction`.
* A transaction calling `RequestLock` or `EndTransaction` is guaranteed not to be waiting for a lock. Intuitively, once a transaction starts waiting, it is suspended and cannot perform other actions.

Nevertheless, handling violations, for example by throwing an exception, is recommended to make debugging easier.

## Differences from Real Systems

Real systems do not normally rebuild the graph and search for cycles on every lock request. A common approach is:

* If a transaction cannot acquire a lock, put it into a waiting state.
* If it waits for a long time, wake it to check whether it is involved in a deadlock.
* Search for a cycle starting at that transaction's vertex.
* If a cycle is found, abort one of its transactions.

## Additional Heuristics

Releasing a lock lets other transactions acquire it. This can create a deadlock that could not previously be detected because only edges between waiting transactions and current lock holders were checked.

Real implementations may reorder lock queues to avoid such deadlocks.

You do not need to handle this in this assignment. Since we abort the transaction that called `RequestLock`, and a transaction cannot wait for two locks at once, releasing a lock cannot create a deadlock. Proving this is left as an exercise.
