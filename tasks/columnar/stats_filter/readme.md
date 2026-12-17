# Block Filtering with Min/Max Statistics

A columnar file stores statistics for individual blocks: each column's minimum and maximum
values. Sometimes this is enough to skip a block entirely or prove that a predicate matches
every row in the block.

Implement `db::stats_filter::Evaluate` in `db/access/columnar/stats_filter.cpp`.
The function receives an existing predicate tree and an `IStatsGetter` statistics source.
It must use metadata only.

## Input and Result

The block is non-empty; column values have type `int64_t` and contain no `NULL` values.
`GetStats(column)` returns an inclusive range `[min, max]` containing all values in the column,
or `std::nullopt` if statistics are unknown.
`min <= max` is guaranteed. Missing statistics do not mean there are no rows.
The entire `int64_t` range is supported, including its minimum and maximum values.

The evaluation result is:

* `Match::kNone`: the predicate matches no rows.
* `Match::kAll`: the predicate matches every row.
* `Match::kMaybe`: statistics are insufficient; any actual result is possible.

An incorrect `kNone` causes data to be skipped during reading. An incorrect `kAll` treats
non-matching rows as matches. When uncertain, return `kMaybe`.
