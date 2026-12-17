# Snapshot Isolation

## Description

In Two-Phase Locking, transactions block each other and must wait. In Optimistic Concurrency Control,
a conflict is usually found only during validation, after the transaction has done all its work and must be aborted.

Snapshot Isolation avoids these problems and allows readers and writers to proceed without blocking each other:
each transaction reads an immutable snapshot of the database as of its `Begin`, and new value versions
are published only during `Commit`.

The trade-off is weaker guarantees. Unlike the other approaches, Snapshot Isolation does not guarantee
serializability. In particular, it permits the write skew anomaly, which you will address in the next assignment,
Serializable Snapshot Isolation.

A transaction sees its own uncommitted changes. Commit checks ONLY write-write conflicts: if another transaction
has committed a change to the same key since this transaction began, the current transaction must return
`CommitResult::kWriteConflict`.

## Interface

Implement the methods of `TransactionalStore`:

* `Begin` starts a transaction and fixes its snapshot.
* `Read` reads a key from the transaction's snapshot, accounting for its own changes.
* `Write` and `Delete` add changes to the transaction's local change set.
* `Commit` validates the transaction and either commits it or returns `CommitResult::kWriteConflict`.
* `Abort` aborts the transaction and discards its changes.

Several structures declared in `private` may help with the implementation, but using them is optional.

## Tasks

1. Study the `TransactionalStore` interface and add storage for transactions, logical time, and version chains for each key. You may reuse structures you have already implemented.
2. In `Begin`, record the new transaction's snapshot timestamp.
3. In `Read`, first check the transaction's local changes, then select the latest committed version
   that existed at `Begin`.
4. In `Write` and `Delete`, keep changes local until commit.
5. In `Commit`, first check write-write conflicts for all modified keys, then atomically publish the new versions.
   If a conflict occurs, publish none of the transaction's changes.
6. Reject operations on unknown or already completed transactions.

Removing obsolete versions is not required in this assignment.

## References

* [A Critique of ANSI SQL Isolation Levels](https://www.microsoft.com/en-us/research/publication/a-critique-of-ansi-sql-isolation-levels/)
* [Transaction Isolation in PostgreSQL](https://www.postgresql.org/docs/current/transaction-iso.html)
