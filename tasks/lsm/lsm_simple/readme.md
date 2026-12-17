# LSM-Tree

## Prerequisites

* [memtable](../memtable/readme.md)
* [sstable](../sstable/readme.md)
* [merge](../merge/readme.md)

---

## Description

An LSM-tree (Log-Structured Merge Tree) is a key-value data structure designed for heavy write workloads.

## Structure

An LSM-tree has two components:

* MemTable: an in-memory key-value structure.
* SSTable: an immutable sorted collection of key-value pairs stored on disk.

There is one MemTable (in practice, there may also be a second, frozen MemTable, but we do not need one in this assignment). SSTables are organized into levels. The total volume of entries stored at a level grows exponentially from one level to the next.

### Put/Delete

* Write the entry to the MemTable.
* If the MemTable exceeds its size limit, turn it into an SSTable and save it to disk. The MemTable is then empty and can be filled again.

### Get

* Search the MemTable. If it contains the key, return the result.
* Otherwise, visit the levels in order, select the relevant SSTables, and search them.

### Compaction

The descriptions of Put and Get explain which data is in memory and which is on disk, but not how SSTables are organized into levels. Compaction handles that organization.

In this assignment, implement the simplest possible compaction: when level `x` has too much data, merge all data from levels `x` and `x + 1` and write the result to level `x + 1`.

In general, when a trigger condition is met, such as a level containing too much data, data from level `x` is written to level `x + 1`.

### MemTable

When the MemTable reaches a certain total key size, it must be turned into an SSTable.
There are two options:

* Insert the key first, then check the size and flush to an SSTable if the limit is exceeded. The active MemTable then contains 0 entries.
* Check the size first, flush if the next insertion would exceed the limit, then insert the key into the MemTable. The active MemTable then contains 1 entry.

Both options are acceptable. Think about the problems caused by leaving the MemTable almost empty after a flush. You may implement an approach that avoids them, but keep in mind that some tests may implicitly assume the entire MemTable is converted into one SSTable.

## Invariants

The reference solution uses the following approach:

* At level zero, SSTables may have overlapping key ranges and are stored in creation order. This layout is called tiered.
* At levels `>= 1`, SSTables are sorted by user-key range and do not overlap. This layout is called leveled.
* Level `x` overflows at `l0_capacity * level_size_multiplier^x` files. Both parameters must be at least 2.
* On overflow, all files in that level are merged with all files in the next level.
* The result is split into SSTables with a target size of `max_sstable_size`. After installing the result, check the levels again. This may trigger compaction at the next level, and so on.
* File size is bounded by `max_sstable_size`. The last file in a batch may be significantly smaller. A file may also exceed the target size when necessary to keep many versions of one key together: a leveled layout must not split entries for the same key across files.
* Flushing the MemTable creates one file at L0.

## Implementation

Responsibilities are divided as follows:

* `ILevelsProvider` stores information about all SSTables.
* The LSM-tree wraps `IMemTable` and `ILevelsProvider`, translating user operations into MemTable and SSTable operations.
* Compaction logic has two parts:
    * `ICompactionPicker` chooses the files to compact.
    * `Compactor` creates new compacted files from the selected input files.

### Time-Travel Queries

Each entry receives a `sequence_number`. All versions of keys are retained, allowing queries against older data versions.

Eventually, obsolete data must be removed. The proposed contract is that the user specifies how far into the past queries must remain supported, and the class may discard unnecessary older versions. The `PinHistory` method implements this logic.

Let `H` be the minimum history boundary among live pin objects, or the current sequence number if there are none. For each key, compaction retains:

* All versions with a number `> H`.
* The first, meaning newest, version with a number `<= H`, which determines the key's state at `H`.
* All other older versions should be removed.

Tombstones require special care. A tombstone with a number `<= H` may be removed along with older versions only if no other files contain an older value for that key. Otherwise, a query at `H` could return an obsolete, deleted value.
To avoid inspecting other files, use a conservative check: allow tombstones to be dropped only when compaction includes the bottommost level. The `drop_tombstones` field in `CompactionPlan` represents the result of this check.

## Tasks

1. Copy your code from `memtable`, `sstable`, and `merge`.
2. Implement `Put`, `Delete`, and `Get` without compaction: each MemTable flush simply adds an SSTable to level zero.
3. Implement compaction while retaining all value versions.
4. Implement compaction selection and invoke compaction from your LSM-tree implementation.
5. Add `PinHistory` support: during compaction, discard obsolete versions older than the pinned boundary where permitted.

## References

* [LSM in LevelDB](https://github.com/google/leveldb/blob/main/include/leveldb/db.h)

## Papers

* [The Log-Structured Merge-Tree (LSM-Tree) (P O'Neil, E Cheng, D Gawlick, E O'Neil. 1996)](https://www.cs.umb.edu/~poneil/lsmtree.pdf)
* [Constructing and Analyzing the LSM Compaction Design Space (S Sarkar, D Staratzis, Z Zhu, M Athanassoulis. 2022)](https://vldb.org/pvldb/vol14/p2216-sarkar.pdf)
