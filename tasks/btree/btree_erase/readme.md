# B-Tree

## Prerequisites

* [btree_scan](../btree_scan/readme.md)

---

## Tasks

1. Copy your code from `btree_scan`.
2. Add basic deletion support by removing values from leaves.
3. Add merging: if a parent has two underfull children, merge them into one node and remove the corresponding entry from the parent. If the parent becomes underfull, merge it with a sibling, and so on. If the only two nodes at depth 1 are merged, the root will have one child. Remove the root and make the merged node the new root.
