# MemTable

## Description

A MemTable is an in-memory data structure used to build an LSM-tree. It is essentially a key-value structure with two special requirements:

* It must distinguish an absent key from a deleted key.
* It must support reading any version of the structure. Modifying arbitrary versions is not required, so no sophisticated persistent data structures are needed.

## Key Format

Every insert, update, or delete stores the following information:

* The operation type (insert/update or delete) and its associated data:
    * For an insert/update, also store the value itself.
    * For a delete, explicitly record that the key was deleted, even if it was absent. Assigning an empty value and deleting a key are different operations; in particular, `IMemTable::GetKind` reflects this distinction.
* The time when the operation occurred.

## Key-Value Structure

Skip lists are a common implementation choice. In this assignment, you can use `std::map` instead of implementing a skip list.

## Use in an LSM-Tree

Later assignments will use your MemTable as follows:

* Queries first check the MemTable. If it cannot answer the query, they proceed to data on disk.
* Because memory is limited, the MemTable is periodically flushed to disk and replaced with a new one.
    * `ApproximateMemoryUsage` determines when to flush. The reference solution estimates usage by summing `8 + key.size() + value.size()`. This is imprecise, but use the same estimate so that the tests behave as expected.
    * `MakeScan` reads the entire MemTable state. For convenience, return entries in the comparator order defined in `InternalKey`.

## Tasks

1. Study the `IMemTable` interface and the `InternalKey` sort order in `types.h`.
2. Implement a class derived from `IMemTable` and return it from `MakeMemTable`.
3. Make sure `Get` with a specified version returns the entry with the largest version number that does not exceed the requested one.

## References

* [MemTable in LevelDB](https://github.com/google/leveldb/blob/main/db/memtable.h)
* [SkipList in LevelDB](https://github.com/google/leveldb/blob/main/db/skiplist.h)
