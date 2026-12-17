# Serializable Snapshot Isolation

## Prerequisites

* [Snapshot Isolation](../snapshot_isolation/readme.md)

## Description

Snapshot Isolation (SI) permits write skew because it checks write-write conflicts
but does not track read-write dependencies between transactions.

An edge `A -rw-> B` in the serialization graph means that transaction `A` read a key version and transaction `B`
wrote a newer version that `A` did not see. In general, `A` and `B` need not run concurrently.
For example, write skew may create a cycle `A -rw-> B`, `B -rw-> A`.

A theorem ([Fekete et al., 2005](https://dl.acm.org/doi/10.1145/1071610.1071615)) states that every such cycle
in the conflict graph contains a chain:

```
A -rw-> B -rw-> C
```

Here, `A` and `B` must be concurrent, as must `B` and `C`; `A` and `C` may be the same transaction.
A chain of two rw edges with this pairwise concurrency is called a _dangerous structure_.

Serializable Snapshot Isolation (SSI) can therefore prevent anomalies by tracking rw dependencies between
concurrent transactions without blocking reads.

The converse does not hold: a detected _dangerous structure_ need not belong to a cycle. SSI may therefore
abort "safe" transactions even when the particular execution is serializable. In this assignment,
abort the transaction whose operation added the final edge of the _dangerous structure_.

The public `TransactionalStore` interface remains the same.

## Tasks

1. Copy your Snapshot Isolation implementation.
2. Track rw dependencies between concurrent transactions in both orders: read-before-write and write-before-read.
3. Look for chains `A -rw-> B -rw-> C` where `A` and `B` are concurrent and `B` and `C` are concurrent.
   On finding such a chain, mark the selected transaction as doomed. Its `Commit` must return
   `CommitResult::kSerializationFailure` without publishing changes.
4. Retain committed transactions' read information while active concurrent transactions may need it.
   On `Abort` or serialization failure, remove the associated edges; think about why.

## References

* [Serializable Snapshot Isolation in PostgreSQL](https://github.com/postgres/postgres/blob/master/src/backend/storage/lmgr/README-SSI)
* [Making Snapshot Isolation Serializable](https://dl.acm.org/doi/10.1145/1071610.1071615)
