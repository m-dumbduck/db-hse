# Buffer Pool

In `db`, the data being accessed is divided into pages called `IFrame`. Each page is identified by an `int16 table_id` and an `int48 page_id`.

Pages represent data stored on disk. A user can acquire a page, read it, and possibly modify it (in which case the page must be marked dirty).

Reading from and writing to disk on every page access would be very inefficient.

`BufferPool` does the following:

* Keeps memory usage within a fixed budget.
* Caches frequently used pages.
* Guarantees that a page remains in memory while someone holds a pointer to its `IFrame`.
* Helps ensure that multiple writers do not modify the same data simultaneously (this is outside the scope of the assignment because `db` is currently single-threaded).

## Invalidate

Consider a table consisting of two pages.
A user works with it, then calls `Truncate` to shrink the file to one page.
Later, the user calls `Truncate` to grow it back to two pages.
The second page must be filled with zeros by default.
If `BufferPool` simply cached pages, it could return the old page instead.
The `Invalidate` method prevents this problem by indicating that a cached page must be discarded.

If someone calls `Invalidate` for a page in `BufferPool` while a reference to it still exists, throw an exception.

## Cache Pollution

LRU is a natural first choice for a cache replacement policy. It has a drawback: a query that reads every page (for example, `SELECT * FROM table`) evicts all previously cached pages. You can implement LRU-K, 2Q-LRU, or your own policy that prevents large queries from evicting frequently used pages.

**Note.** Suppose an ideal cache with space for M entries, knowing all requests in advance, incurs T cache misses. LRU with space for 2M entries is known to incur at most 2T misses. Think about why so many caching policies exist despite this property of LRU.

## Hint

* `std::shared_ptr` tracks the number of copies. If **you** created a `std::shared_ptr` and its count is one, there are no other users of the object.

## Tasks

1. Implement a cache of your choice.
2. Implement pinning: prevent a page from being evicted while a user holds it.
3. Implement a replacement policy that keeps a popular page from being evicted by a single scan.

## Benchmark

The assignment includes a benchmark, but it does not affect grading.
Feel free to experiment with it.

## Further Reading

* [interdb.jp](https://www.interdb.jp/pg/pgsql08/index.html)
* [Buffer pool in PostgreSQL](https://github.com/postgres/postgres/blob/b63952a7811319a6525a9ea23afa294a900fa895/src/include/storage/bufmgr.h)
* [Buffer pool in SQLite](https://github.com/sqlite/sqlite/blob/90916e5ba0c5dce5a3fcad6394029b740780ea14/src/pager.c)
* [LRU-K](https://dl.acm.org/doi/pdf/10.1145/170036.170081)
* [2Q-LRU](https://www.vldb.org/conf/1994/P439.PDF)
