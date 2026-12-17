# Range Protection

## Description

A transaction that reads using a predicate depends on more than the rows it finds:
inserting a new row into the range can also change the result.
Detecting these conflicts requires registering read ranges and finding affected transactions
when a key is written.

Implement `db::concurrency::RangeProtection` in `db/concurrency/range/`.
The structure tracks ranges and returns transaction IDs. The caller decides whether to lock,
wait, or abort; you do not need to implement those protocols in this assignment.

## Data and Interface

`Key` and `TransactionId` are byte arrays of type `std::vector<uint8_t>`.
Keys are compared lexicographically, like ordinary vectors.

Implement these operations:

* `Protect(transaction_id, range)` registers a transaction's read range.
* `FindAffectedTransactions(key, writer_id)` returns the IDs of all transactions with at least one
  registered range containing `key`. Exclude `writer_id` from the result.
* `ReleaseTransaction(transaction_id)` removes all ranges registered by that transaction.

## Benchmark

The assignment includes a benchmark that a naive solution will not pass. Implement an efficient
data structure for finding overlapping intervals. The authors suggest a treap, but you may use
another suitable structure.

## Example

```cpp
RangeProtection protection;
protection.Protect({1}, {.left = {10}, .right = {30}});
protection.Protect({1}, {.left = {20}, .right = {40}});
protection.Protect({2}, {.left = {15}, .right = {25}});

// For key {22} and writer {2}, the result is {{1}}.
// For key {40}, the result is empty (right boundaries are excluded).
```
