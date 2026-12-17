# LSM-Tree with Granular Compaction

## Prerequisites

* [lsm_simple](../lsm_simple/readme.md)

---

## Compaction Granularity

The naive LSM-tree implementation works well except that some operations can take an unreasonably long time: a single operation may rewrite the entire table.

In this assignment, implement more granular compaction. The previous task allowed moving an entire level down at once. Here, move only one source SSTable at a time.

Select one SSTable from the source level and merge it with all SSTables in the next level whose key ranges overlap. Keep the same level organization as before: L0 is tiered, and all other levels are leveled.

When moving from a tiered level to a leveled level, always select the oldest source SSTable. Otherwise, older values may remain at the upper level and hide newer ones during top-down lookups. When moving between leveled levels, you may choose any source SSTable. In all cases, the resulting SSTable ranges must remain non-overlapping at leveled levels.

## Compaction Policies

The following options can influence compaction:

* Data layout determines how data is organized within a level:
    * Leveling: all SSTables at a level have non-overlapping key ranges. Think of the level as a sorted array, called a run, which may be split into several SSTables for convenience.
    * Tiering: SSTables at a level may overlap in key range. Think of the level as `k` sorted arrays, each of which may be split into several SSTables.
    * Some levels may use leveling and others tiering.
* Trigger determines when to move data, a set of SSTables, from level `x` to level `x + 1`. Possible criteria include:
    * Level size in bytes.
    * Number of sorted runs in the level.
    * SSTable age.
* Granularity determines how much data to move from level `x` to level `x + 1`:
    * Level: move all data from the level down one level.
    * Run: move one sorted run, consisting of several SSTables, down one level.
    * File: move one SSTable down one level.
* Data movement policy determines which data to move from level `x` to level `x + 1` when granularity is smaller than a whole level:
    * Round-robin: use a counter to cycle through levels and move SSTables down one at a time.
    * Least overlapping parent: move the SSTable that overlaps the fewest SSTables in the next level.
    * Coldest: choose the file that has gone longest without a Get request.
    * Oldest: choose the file created earliest.
