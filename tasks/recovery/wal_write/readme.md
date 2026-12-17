# WAL Storage

## Motivation

The previous assignment used force + no-steal, which has two clear drawbacks:

* No-steal keeps a large amount of data in memory without allowing it to be flushed to disk.
* Force requires all transaction changes to be flushed before commit is acknowledged, which can take a long time.

Consider the opposite combination, steal + no-force:

* **Steal:** changes made by an uncommitted transaction may be flushed to disk to free memory.
* **No-force:** not all transaction changes need to be flushed before commit is acknowledged.

We will use a Write-Ahead Log (WAL). Before data changes reach disk, log their old and new values.
Before acknowledging a commit, flush the log through the commit record. After a crash, WAL can then redo changes
from committed transactions and undo changes from uncommitted ones.

## WAL Model

You may recognize this architecture from the lecture. If not, review the lecture and understand how WAL works first.

![WAL components in memory and on disk](readme-assets/wal-architecture.png)

The assignment consists of these components:

* `LogBuffer` accumulates WAL records in memory and sends them to `StableLog`.
* `StableLog` stores the durable portion of WAL on disk.
* `ILogRecordMarshaller` serializes and deserializes WAL records.
* `IDatabaseCache` stores current changes in memory.
* `IPersistentStorage` stores the database state on disk.
* `Database` connects these components and executes transactions.

`IDatabaseCache`, `IPersistentStorage`, and `ILogRecordMarshaller` are already implemented.
You must implement `LogBuffer`, `StableLog`, `Database`, and, in the next assignment, recovery.

This assignment covers WAL writing and normal transaction execution.

## WAL Records

`db/wal/types.h` provides these record types:

* `BeginRecord`: transaction start.
* `ChangeRecord`: a key change with old and new values.
* `CommitRecord`: successful transaction completion.
* `AbortRecord`: successfully completed transaction rollback.

The `Database` constructor receives an implemented `ILogRecordMarshaller` that serializes and deserializes these records.

## Components

### DatabaseCache and PersistentStorage

`DatabaseCache` is a cache with a key-count limit and `Lookup`, `Put`, and `Delete` methods.
`Lookup` distinguishes three cases: the key is absent from the cache, the cache contains a value, or the key is deleted in the cache.

When inserting a new key into a full cache, `Put` and `Delete` return `false`.
Use `Flush` to write the entire cache to disk and clear it.

`PersistentStorage` also provides `Get`, `Put`, and `Delete`. Each operation reaches disk immediately.

### LogBuffer and StableLog

`LogBuffer::Flush` must serialize buffered records, append them to `StableLog`, and remove them from memory only
after the write succeeds.

Use `fsync` when writing the log; otherwise, the data is not guaranteed to have reached disk.

## Requirements

* Before `IDatabaseCache::Flush`, flush the log to `StableLog`. No change may reach disk before its WAL record.
* `Commit` completes only after all transaction records, including `CommitRecord`, are in `StableLog`.
* If `Put` or `Delete` returns `false`, flush the log, then the cache, and retry the write.
* `Abort` undoes the transaction's changes, flushes the rollback to disk, and only then writes `AbortRecord`. Recovery in the next assignment skips aborted transactions, so their rollback must already be on disk.
* The constructor calls `Database::Recover`; you may leave it empty in this assignment.
* The `Database` destructor flushes nothing: the tests use destruction to simulate a crash.

## Guarantees

The following assumptions simplify implementation and testing:

* `Database` is not accessed from multiple threads.
* Transactions may be concurrent, meaning active at the same time, and their operations may interleave. However, concurrent transactions cannot access overlapping key sets. Formally, if transactions $i$ and $j$ are active simultaneously, $(W_i \cup R_i) \cap (W_j \cup R_j) = \varnothing$, where $W_i$ and $R_i$ are the write and read sets.
* Transaction operations are well formed: there are no duplicate calls to `Begin`, `Commit`, `Abort`, and so on.
* No crashes occur during `LogBuffer::Flush`. Think about how to support recovery from a crash inside this method.

## Testing

In addition to ordinary tests, a crash test starts `Database` in a child process, stops it before the k-th write to
`IPersistentStorage`, and kills it. The test then checks that every change that reached disk was already in WAL.
See `tests/test_wal_write_crash.cpp` for details.
