# WAL Checkpoint

## Prerequisites

* [WAL Storage](../wal_write/readme.md)
* [WAL Recovery](../wal_recovery/readme.md)

## Motivation

WAL grows indefinitely, so eventually it makes sense to remove an old prefix that recovery no longer needs.
The simplest approach is to stop adding WAL events, wait for every transaction to finish, and flush the entire cache.
The old records are then unnecessary.

Waiting for transactions and flushing the entire cache can take a long time. We want to reduce the log size
without waiting for active transactions or flushing all dirty keys.

To do this, WAL records which transactions are still active and which keys have not been flushed.
These records form a *fuzzy checkpoint*. In this assignment, implement checkpoint creation and recovery from checkpoints.
You do not need to remove the WAL prefix.

## Algorithm

To create a checkpoint, first write its beginning, then a snapshot of active transactions and dirty keys.
Do not flush the cache. If the database crashes between these records, ignore the incomplete checkpoint.

Recovery now has three phases: **analysis** starts at the latest completed checkpoint and updates the active transaction
and dirty key tables; **redo** repeats changes starting at the oldest `recLSN`; **undo** rolls back incomplete transactions.
During undo, log each compensating change before applying it so that recovery can recognize an undo already performed after another crash.
Review the lecture on WAL and recovery.

This assignment uses a simplified version of the lecture algorithm: it operates on keys instead of pages, has no `PageLSN`,
and stores transaction begin LSNs for undo while scanning the log backward. Transaction operations do not run during checkpoint creation.

## Provided Components

`db/wal/types.h` declares `BeginCheckpointRecord`, `CheckpointRecord`, and `CompensationRecord`, along with their fields.
`CheckpointRecord` contains mappings for active transactions (`tx_id → begin LSN`) and dirty keys
(`key → recLSN`, the LSN of the first change after the cache was flushed).

The `ILogRecordMarshaller` implementation supplied by the tests already supports serialization and deserialization
of the new record types.

## Tasks

1. Copy your `Database` implementation from WAL Storage and WAL Recovery.
2. Maintain a dirty key table: the first change after `IDatabaseCache::Flush` sets `recLSN`. The cache is guaranteed to be flushed in full. Implement `Checkpoint()`; it must **not** flush the cache.
3. At startup, find the latest **completed** checkpoint. Start analysis there and process subsequent records to reconstruct active transactions and dirty keys. If there is no checkpoint, use ordinary recovery from the previous assignment.
4. During redo, replay the history of change and compensation records starting at the minimum `recLSN`. During undo, reverse changes from incomplete transactions in reverse order and append `CompensationRecord` and `AbortRecord`. A transaction's history may begin before both the checkpoint and `recLSN`.

Important details:

* LSNs are consecutive, starting at 0, and continue after checkpoint recovery.
* The begin-checkpoint record must reach disk before the snapshot is written.
* Ordinary `Abort` must also write a `CompensationRecord` before each undo change. Redo repeats the entire history, including changes from already aborted transactions; without compensation records, their rollback would be lost during recovery.
* `CompensationRecord::undone_lsn` is the LSN of the undone `ChangeRecord`; `value` is the value restored to the key. `CheckpointRecord::begin_lsn` is the LSN of the corresponding `BeginCheckpointRecord`.

Retain WAL after checkpoint recovery: the next recovery may need records preceding the checkpoint.
You may read the entire file during recovery to find the latest completed `BeginCheckpointRecord` and `CheckpointRecord` pair.

Tests also stop the process between checkpoint begin and end records, and during undo after a compensation record is written.
In both cases, a restart must recover the correct values.
