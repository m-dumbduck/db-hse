# K-Way Merge

Given `k` sorted datasets, implement their merge into a single sorted dataset.

## Heap-Based Solution

* Suppose a prefix of the result has already been produced. The next element must be chosen from the first unconsumed element of each of the `k` datasets.
* You can find the next element in `O(k)` time and append it to the result.
* Alternatively, maintain a heap of `k` elements, each containing a value and its source dataset. The next element to append is at the heap root. After extracting it, fetch the next element from the corresponding dataset and insert it into the heap.

## Reduction to 2-Way Merge

* Let `f(a, b)` solve the problem for two datasets.
* Then `f(a_1, a_2, ..., a_k)` can be reduced to `f(a_1, f(a_2, ...))`.
* This approach has quadratic complexity.
* Refine it to match the efficiency of the heap-based solution, assuming equally sized datasets.

## Constraints

Often, only a prefix of the merged result is needed. Make sure you do not fetch elements from the input datasets unnecessarily.

## Tasks

1. Implement `KWayMerger` in `merge.h`.
2. Check that the stream works correctly when some input streams are empty and when there are no input streams at all.

## References

* [K-way merge algorithm on Wikipedia](https://en.wikipedia.org/wiki/K-way_merge_algorithm)
