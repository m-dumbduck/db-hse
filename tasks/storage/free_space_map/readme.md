# Free Space Map

While solving [heap_table](../heap_table/readme.md), you may have noticed a problem when inserting a row:

* Inserting into the last page does not reuse space in previously allocated pages.
* Inserting into existing pages requires a slow search for a page with enough free space (this is how the naive `FreeSpaceMap` in the `HeapTable` assignment worked).

To address the second problem, implement an auxiliary data structure called `FreeSpaceMap`.

To keep the structure compact, store approximate free-space information for each page, with a resolution of 1/256 of the page size.

The task can therefore be described as follows:

* There is an array `a[0]`, ..., `a[n-1]`, where `n` is the number of pages in the table. All `a[i]` values are between 0 and 255.
* An element may be appended to the array (a new page is added to the table).
* An element may be removed from the end of the array (the last page is removed from the table).
* Any array element may be assigned a value (inserting or deleting a row changes the free space in a page).

The storage structure must meet these requirements:

* It must be a tree of height `log_b(n)`, where `b` is on the order of the `FreeSpaceMap` page size.
* Each element must take 1–2 bytes:
    * 1 byte if values within a page are stored as an array.
    * 2 bytes if values within a page are stored as a segment tree for range maximum queries.
* Indexing must be implicit. Since insertions and deletions only happen at the end of the array, we can derive a precise formula for adding nodes to the tree and determining a node's children and parent from its index. See PostgreSQL's [`fsm_logical_to_physical`](https://github.com/postgres/postgres/blob/85b380162cd6c66752d1dd020a2d9700da0903c9/src/backend/storage/freespace/freespace.c#L454) function.

## Tasks

1. Study the tests.
2. Implement the solution for height 1.
3. Extend the solution to greater heights.

## References

* [Free Space Map in PostgreSQL](https://github.com/postgres/postgres/tree/85b380162cd6c66752d1dd020a2d9700da0903c9/src/backend/storage/freespace)
