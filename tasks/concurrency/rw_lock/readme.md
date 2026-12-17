# Read-Write Lock

## Description

In this assignment, implement a read-write lock:

* Multiple entities may hold a Read lock simultaneously.
* Only one entity may hold a Write lock, and no Read locks may be held at the same time.

## Implementation

Maintain the set of transactions holding locks and the set of transactions waiting for locks. Update these sets whenever a transaction releases a lock.

No `std::mutex` or other synchronization primitives are needed.
`ReleaseLock` returns a vector of IDs of transactions that acquired the lock as a result of that release.
If a writer is first in the queue, return one ID. If readers are first, return the entire initial group of readers
in request order.
An external component can then resume those transactions without scanning all waiters.
`CurrentHolders` and `CurrentWaiters` return state snapshots sorted by transaction ID.

## Guarantees

* A transaction requesting a lock is guaranteed not to hold either a Read or a Write lock on that item already.
* A transaction releasing a lock is guaranteed to hold it.

Nevertheless, handling violations, for example by throwing an exception, is recommended to make debugging easier.

## Starvation

It may seem natural to grant a new Read request whenever Read locks are already held. Unfortunately, this can leave a waiting writer blocked forever in some scenarios.

Implement a fair solution that grants locks in request order.

## Upgrade

Consider a transaction performing `x += 1`.
This will probably be split into `Read(x)` and `Write(x)`.
It seems reasonable to acquire a Read lock on `x` and upgrade it to a Write lock just before writing.

Unfortunately, this is difficult:

* Releasing the Read lock before acquiring a Write lock allows another transaction to intervene.
* Acquiring a Write lock while keeping the Read lock can deadlock: two transactions may both hold Read locks and request Write locks.

A separate Upgrade lock solves this problem. The lock then works as follows:

* Multiple transactions may hold Read locks, and at most one transaction may hold an Upgrade lock.
* A Write lock excludes all other locks.
* The holder of an Upgrade lock may queue for a Write lock. The upgrade completes once all Read locks have been released.

You do not need to implement upgrades in this or subsequent assignments. Users of the read-write lock are guaranteed to behave as follows:

* If they know they will only read, they acquire a Read lock.
* If they might write, they acquire a Write lock. This reduces potential concurrency.
