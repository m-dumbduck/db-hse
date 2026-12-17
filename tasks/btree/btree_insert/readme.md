# B-Tree

## Prerequisites

* [btree_page](../btree_page/readme.md)

---

This assignment describes all B-tree assignments together so that, from the first task, you understand how the tree will be used later.

## Structure

**Note.** All keys are guaranteed to be distinct. Keys are guaranteed to be sufficiently small relative to the page size.

The B-tree is stored in a single file divided into pages of the following types:

### 1. Metadata Page

Stores information about the tree root. Page zero of the file is guaranteed to be the metadata page.

```
┌──────────────┬──────────────┐
│ PageType     │ RootPageId   │
│ (kMetadata)  │ (uint32)     │
└──────────────┴──────────────┘
```

### 2. Internal Page

Contains separator keys (only the fields used by the comparator; storing all tuple fields is also correct, but takes slightly more space) and pointers to child nodes.
Specifically, the minimum key in subtree `PageId[i]` is guaranteed to be at least `Key[i]`, and the maximum key in subtree `PageId[i - 1]` (or `FirstPageId` when `i = 0`) is less than `Key[i]`.

```
┌──────────────┬──────────────┬────────────────┬──────┬─────────┐
│ PageType     │ FirstPageId  │ Key1 │ PageId1 │ Key2 │ PageId2 │
│ (kInternal)  │ (uint32)     │      │ (uint32)│      │ (uint32)│
└──────────────┴──────────────┴──────┴─────────┴──────┴─────────┘
```

**Important:** Do not explicitly store a minimum key for the zeroth tuple; store only the page identifier. You can treat its key as negative infinity. Explicitly storing a subtree's minimum key only adds complications, including the need to keep it updated. With this internal-page layout, an operation modifies only one page unless rebalancing is required because a page overflows or becomes underfull.

The tree may have no internal pages. This happens only when it has at most one leaf page, which is then the root.

### 3. Leaf Page

Contains the data itself.

```
┌──────────────┬──────────────┬─────────────┬────────┬─────────┐
│ PageType     │ PrevPageId   │ NextPageId  │ Tuple1 │ Tuple2  │
│ (kLeaf)      │ (uint32)     │ (uint32)    │        │         │
└──────────────┴──────────────┴─────────────┴────────┴─────────┘
```

All leaf pages also form a doubly linked list. This allows traversal of the leaves without visiting all internal pages. You do not have to implement this logic in this task, but maintaining pointers to neighboring leaf pages is recommended because it makes other methods easier to implement.

## Operations

### Insert

To insert a tuple, find its leaf page. If there is no space, split the page in two and insert the tuple into the appropriate page. Then insert a separator tuple into the parent, and continue upward as needed.

### Erase

Deletion is more complicated than insertion. When a page contains too little data, rebalance the tree; otherwise, an entire page could end up being allocated for each tuple.
Rebalancing works as follows:

* If a sufficiently full sibling with the same parent exists, borrow one or more keys from it. Remember to update the separator in the parent.
* If all siblings are underfull, merge with one of them.

For this set of assignments, implementing merges with an underfull sibling is sufficient.

### Scan

Find the first tuple, then read pages in the order of the doubly linked list.

**Note.** It may seem that the doubly linked list is needed for the following reasons:

1. Reading internal nodes is too expensive. This is not quite true: there are an order of magnitude fewer internal nodes than leaf nodes.
2. Reading data sequentially means reading pages that are adjacent on disk. This is not quite true either: leaf pages can be scattered on disk.

Think about, or look up, another benefit of keeping the leaf level as a doubly linked list.

## Tasks

1. Copy your code from `btree_page`.
2. Study the structures already implemented in `btree.cpp`.
3. Implement `FindEqual`: descend from the root to a leaf and search within it. The tests use it to check insertions, so start here.
4. Make the implementation work while the tree consists of a single page. Simply throw an exception when the page overflows.
5. Handle splitting the first page in two and adding a root.
6. Make the implementation work for a tree of height 2 (a root and its children).
7. Handle a full tree of height 2 that needs to grow another level.
8. Start implementing height 3. At this point, you will probably encounter duplicated code or recursion. Identify the shared and unique parts of each operation: some will apply only to leaves, some to internal nodes, and some to increasing the tree height.

## Recommendations

Consider adding a utility that prints the entire tree state.
It will help you find bugs faster.

## References

### Helpful Resources

* [B-tree on Wikipedia](https://en.wikipedia.org/wiki/B-tree), including rebalancing conditions and algorithms. Avoid the Russian-language version.
* [B-tree visualization](https://www.cs.usfca.edu/~galles/visualization/BTree.html)

### Implementations in Real Systems

* [B-tree in PostgreSQL](https://github.com/postgres/postgres/blob/master/src/backend/access/nbtree/README)
* [B-tree in SQLite](https://github.com/sqlite/sqlite/blob/master/src/btree.c)

### Papers

* [P. Lehman and S. Yao,
Efficient Locking for Concurrent Operations on B-Trees](https://www.csd.uoc.gr/~hy460/pdf/p650-lehman.pdf)
