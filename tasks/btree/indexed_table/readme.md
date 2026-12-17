# Indexed Table

## Prerequisites

* [btree_erase](../btree_erase/readme.md)
* [heap_table](../../storage/heap_table/readme.md)

---

In this assignment, combine table storage with indexes.

## Structure

`IIndexedTable` wraps an arbitrary `ITable` and adds a set of secondary indexes based on the B-tree you have already implemented.
The wrapper exposes all `ITable` methods, plus methods such as `AddIndex` and `MakeIndexScan`.
Whenever the data changes, the indexes must be updated as well.

### Index Storage Format

Suppose a table stores columns `(a, b, c, d, e)` and we want fast lookups by `(a, c)`. The B-tree stores `(a, c)` as the key and `TupleId` as the value.

## Tasks

1. Copy your code from `heap_table` and `btree_erase`.
2. Implement `MakeIndexTuple(tuple, tuple_id, key_positions)`: construct a tuple from the required columns (see the example above) that can be passed to the B-tree.
3. Implement the `IndexedTableImpl` methods. Most of the work consists of calling `HeapTable` and B-tree methods for the table.
4. Implement tuple retrieval through an index: `MakeIndexForwardScan(index_name, lower, upper)` and `MakeIndexBackwardScan(index_name, upper, lower)`. Retrieve `TupleId` values from the B-tree, then use them to fetch the actual tuples from `HeapTable`.
