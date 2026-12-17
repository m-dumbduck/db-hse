# Page Layout

## Prerequisites

* [marshalling](../marshalling/readme.md)

---

Previously, we learned to serialize a single tuple. Now we need to store multiple tuples in one page.

## Layout

A page is implemented on top of a raw byte buffer (`IFrame`), which can be interpreted in any way (if the page has not been initialized yet, this buffer is filled with zero bytes). Typically, the first bytes hold a fixed-size header, and the remaining space stores the tuples themselves.

PostgreSQL uses the following layout:

```
┌────────────────┬─────────────────────────────────┐
│ PageHeaderData │ linp1 linp2 linp3 ...           │
├───────────┬────┴─────────────────────────────────┤
│ ... linpN │                                      │
├───────────┴──────────────────────────────────────┤
│           ^ pd_lower                             │
│                                                  │
│             v pd_upper                           │
├─────────────┬────────────────────────────────────┤
│             │ tupleN ...                         │
├─────────────┴──────────────────┬─────────────────┤
│       ... tuple3 tuple2 tuple1 │ "special space" │
└────────────────────────────────┴─────────────────┘
```

`linp[i]` is the offset of the i-th tuple within the page (pointers cannot be stored because they are meaningless on disk), and `tuple[i]` is the serialized tuple.

## Deletion

Free space lies between `pd_lower` and `pd_upper`. When deleting a tuple, simply mark it as deleted somewhere within the page. Calling `Delete` on one tuple must not affect other tuples.

The `Vacuum` operation reclaims the space occupied by deleted tuples. After it runs, no deleted tuples should remain in the page. Tuple identifiers may change.

## Additional Notes

* Some operations modify data in `IFrame`. These changes must eventually be written to disk. To avoid writing every `IFrame` back to disk, explicitly mark a page as about to be modified before changing it.
* `Vacuum` is expensive. Think about how to quickly determine when it would do no useful work, and skip it in those cases.

## Tasks

1. Copy your code from `marshalling`.
2. Study the [Page.MultipleOperationsTest](tests/test_page.cpp#L22) test.
3. Implement `Page::Header` and its initialization.
4. Implement `AppendTuple`, `LoadTuple`, and `TupleCount`.
5. Implement `DeleteTuple`.
6. Implement `FreeSpace` and `Vacuum`.

## Further Reading

* [interdb.jp](https://www.interdb.jp/pg/pgsql01/03.html)
* [Page layout in PostgreSQL](https://github.com/postgres/postgres/blob/807ee417e562c355360e891f415e6e8e6e4c40ed/src/include/storage/bufpage.h#L25)
* [Page header layout in PostgreSQL](https://github.com/postgres/postgres/blob/807ee417e562c355360e891f415e6e8e6e4c40ed/src/include/storage/bufpage.h#L113)
