# WAL Recovery

## Prerequisites

* [WAL Storage](../wal_write/readme.md)

## Description

The previous assignment covered writing WAL. Now use it to recover after a system crash.

Recovery must run in the private `Database::Recover` method, which the `Database` constructor calls
before the database starts accepting new operations.

## Recovery

Recovery works as follows:

1. Read all WAL records.
2. Classify transactions as committed, aborted, or incomplete. Leave aborted transactions alone: their rollback is already on disk.
3. Redo committed transactions in forward order.
4. Undo incomplete transactions in reverse order.
5. Flush the resulting state from `IDatabaseCache` to `IPersistentStorage`.
6. Clear `StableLog` only after the state has been written to disk.

Think about why this is sufficient for correctness; review the lecture if needed.

Pay attention to these details:

* Recovery itself may be interrupted. Running it again must complete the process.
* The marshaller ignores an incomplete record at the end of the log.
* A transaction's `tx_id` may be reused after it finishes.
* Undo an insertion, where `old_value` is absent, using `Delete`.
* After clearing `StableLog`, LSN numbering may restart.

## Guarantees

The following assumptions simplify implementation and testing:

* `Database` is not accessed from multiple threads.
* Transactions may be concurrent, meaning active at the same time, and their operations may interleave. However, concurrent transactions cannot access overlapping key sets. Formally, if transactions $i$ and $j$ are active simultaneously, $(W_i \cup R_i) \cap (W_j \cup R_j) = \varnothing$, where $W_i$ and $R_i$ are the write and read sets.
* Transaction operations are well formed: there are no duplicate calls to `Begin`, `Commit`, `Abort`, and so on.
* No crashes occur during `LogBuffer::Flush`.

## Testing

In addition to ordinary tests, this assignment includes tests that simulate database crashes to exercise WAL recovery.

They work as follows:

* Start `Database` in a child process.
* Execute several transactions.
* Stop the process before the k-th write to `IPersistentStorage` and kill it from the parent. Some tests also crash recovery itself.
* Create `Database` again and check the contents of `IPersistentStorage`.

See `tests/test_wal_recovery_crash.cpp` for details.
