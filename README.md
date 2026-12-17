# Database Systems

SQL queries and C++ implementations of core database components: storage, indexing, compression, concurrency control, recovery, and query execution.

Based on the [Database Management Systems Development](https://www.hse.ru/en/edu/courses/1163567346) course at HSE University.

## Topics

| Directory | Topics |
|-----------|--------|
| [sql](tasks/sql/README.md) | SQL queries and query plans |
| [storage](tasks/storage) | Serialization, pages, heap tables, buffer pools, free space maps |
| [btree](tasks/btree) | B-trees and secondary indexes |
| [lsm](tasks/lsm) | MemTables, SSTables, Bloom filters, compaction |
| [columnar](tasks/columnar) | PAX storage and compression |
| [concurrency](tasks/concurrency) | Locks, 2PL, OCC, OLLP, snapshot isolation |
| [recovery](tasks/recovery) | Shadow paging, WAL, crash recovery, checkpoints |
| [execution](tasks/execution) | Expressions, filters, joins, aggregation, sorting |

## Build and Test

Requires C++20 and CMake 3.22+.

```bash
cmake -S . -B build
cmake --build build --target test_marshalling
./build/test_marshalling
```

Replace `test_marshalling` with `test_<task_name>` to run another assignment. Add `-DBUILD_BENCHMARKS=ON` when configuring to enable benchmarks.

For SQL (Python 3.11+, SQLite 3.30+):

```bash
cd tasks/sql
python3 checker.py queries.sql
```
