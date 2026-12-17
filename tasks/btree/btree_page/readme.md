# B-Tree Page

## Prerequisites

* [marshalling](../../storage/marshalling/readme.md)
* [page](../../storage/page/readme.md) (recommended)

---

Implement a page that keeps tuples in sorted order.

Also implement two operations needed for the B-tree: merging two pages into one and splitting one page into two.

**Note.** The semantics of `Delete` have changed compared with the `page` assignment: you must now physically remove the row, shift the remaining elements, and reclaim its space immediately.

## Tasks

1. Copy your code from `marshalling`.
2. Implement `AppendTuple`, `LoadTuple`, and `TupleCount`.
3. Implement `DeleteTuple` and `FreeSpace`.
4. Implement `Merge` and `Split`.
