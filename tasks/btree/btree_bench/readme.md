# B-Tree Benchmark

## Prerequisites

* [btree_erase](../btree_erase/readme.md)
* [buffer_pool](../../storage/buffer_pool/readme.md)

**Disclaimer.** This is our first attempt at a benchmark assignment. The benchmark and this README were written by an LLM, and the code may be hard to read. You do not need to study the benchmark itself: your goal is to optimize the solution as a whole, rather than tailor it to the benchmark.

---

## Tasks

1. Copy your code from `btree_erase` and your `buffer_pool` implementation.
2. Make sure the tests pass: optimizations must preserve correctness.
3. Optimize the tree and buffer pool using the benchmark results.

## How the Benchmark Works

The benchmark models using a B-tree as a secondary index. It generates arbitrary keys and uses `TupleId` as the value.

To keep runtime manageable, we impose a small `BufferPool` limit instead of generating large amounts of data. Do not bypass this mechanism by caching pages elsewhere. Memory usage is measured to detect this, although we are not confident that the measurement is reliable. If it interferes with legitimate solutions, let us know and we will disable it.

The benchmark runs three indexes with 1M entries each:

| Index    | Key                               | What to watch for |
|----------|-----------------------------------|-------------------|
| `serial` | int64, monotonically increasing   | Inserts into the rightmost leaf only |
| `email`  | Random string, 8–64 bytes         | Random inserts |
| `status` | int64, 1000 distinct values       | Long runs of equal keys |

Each index goes through five phases:

| Phase    | Workload |
|----------|----------|
| `load`   | Insert all entries |
| `lookup` | Lookups of `k = x LIMIT 10`, with x drawn from a Zipf distribution |
| `scan`   | Forward and backward scans of 100 entries |
| `oltp`   | A mix of lookups, inserts, key updates, deletions, and scans |
| `delete` | Delete 70% of entries, perform lookups, and run a full scan |

This gives 3 data patterns and 5 query patterns, for a total of 15 phases.

## Scoring

The benchmark counts how many pages your solution reads from and writes to the file in each phase. Elapsed time is ignored: on the grading machine it is largely determined by disk accesses and is noisy, whereas access counts remain the same between runs.

For each phase, it divides your solution's `(reads + writes + 1)` by the reference solution's corresponding value. The final `metric` is the geometric mean of the 15 ratios. Lower is better. Reference values are in [benchmarks/reference.txt](benchmarks/reference.txt).

* The assignment is accepted only if `metric` is strictly less than 1, meaning your solution beats the reference.
* Solutions with `metric < 1` enter the leaderboard. Last place receives full credit for the task; first place receives twice that amount; scores for intermediate places are interpolated linearly.
* Rankings are based on submissions made before the deadline. The top entries are checked manually.

A solution is rejected if:

* The tree's results differ from the expected results.
* Its contents differ after reopening the tree from the file.
* Peak memory usage grows by more than the `BufferPool` size plus some allowance.

## Running the Benchmark

CI runs the benchmark as follows:

```
btree_benchmark --entries=20000 --repetitions=1 --reference=benchmarks/reference.txt
```

Disk access counts do not depend on the machine, so a local run produces the same `metric` as CI. Run from the assignment directory so that the path to `reference.txt` resolves correctly.

See the benchmark source file for more details about its parameters.
