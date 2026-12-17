# Optimistic Concurrency Control

## Description

In Optimistic Concurrency Control (OCC), unlike Two-Phase Locking (2PL), transactions do not block each other while reading and writing. The trade-off is that transactions may be aborted even when no _deadlock_ occurs.

OCC keeps changes local and validates a transaction before publishing them. The `Validation` and `Commit` phases execute atomically.

Support two validation modes, selected in the `OccStore` constructor.

### Backward Validation

For the transaction being validated, $T_j$, check successful writing transactions $T_i$ that committed after $T_j$ began:

$$
R(T_j) \cap W(T_i) = \emptyset.
$$

If the intersection is non-empty, abort $T_j$. Commit history is needed as long as active transactions that began before the corresponding commits remain.

### Forward Validation

When $T_j$ commits, compare its write set with the read sets of all other active transactions $T_i$:

$$
W(T_j) \cap R(T_i) = \emptyset.
$$

If the intersection is non-empty, again abort the transaction being validated, $T_j$. A read-only transaction therefore always passes forward
validation, but a long-running reader may force writers to roll back. Read sets are needed only while transactions are active
and are removed as soon as they finish.

## Interface

Implement the methods of `OccStore`:

* `Begin` starts a transaction and records its logical start time.
* `Read` first checks local changes. If the key is not there, it adds the key to the read set and reads
  committed data.
* `Write` and `Delete` keep changes local.
* `Commit` performs the selected validation and atomically publishes the entire write set or aborts the transaction.
* `Abort` discards local changes and removes transaction metadata.
* `CollectGarbage` cleans up the commit history for backward OCC.

`CommitResult::conflict` must identify the transaction and key involved in a conflict. Operations on unknown or
completed transactions must throw `std::logic_error`.

## Garbage Collection

After a successful writing commit in backward OCC, retain its $commit_{ts}$, transaction ID, and write set. This record
is needed by all active transactions that began before that commit.

`CollectGarbage` finds the minimum $start_{ts}$ among active transactions and removes records for which
$commit_{ts} < start_{ts}$. If there are no active transactions, the entire history may be removed. Return the number of
records removed. Read-only, aborted, and conflicting transactions are not added to the history.

Forward OCC does not retain commit history. The supplied part of `CollectGarbage` throws
`GarbageCollectionNotSupported` in `ValidationMode::kForward`; do not change this behavior.

## Tasks

1. Implement read/write sets and reads of a transaction's own changes.
2. Implement backward validation.
3. Implement forward validation.
4. Implement `CollectGarbage` for backward OCC.
