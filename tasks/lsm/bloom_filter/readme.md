# Bloom Filter

## Description

A Bloom filter is a data structure that can quickly determine that a key is absent from a set, with probabilistic behavior when reporting possible membership.

## Parameters

* `n`: number of elements in the set.
* `m`: number of bits allocated to the filter.
* `k`: number of hash functions evaluated.
* `p`: false positive probability.

## Structure

* Create a mask of `m` bits.
* Define `k` hash functions `h[1]`, ..., `h[k]` that map an arbitrary element to a number from `0` to `m - 1`.
* When adding an element `x`, set bits `h[1](x)`, ..., `h[k](x)` to `true`.
* To check whether `x` belongs to the set, inspect bits `h[1](x)`, ..., `h[k](x)`:
    * If any bit is `false`, `x` is definitely absent.
    * Otherwise, `x` may be present.

## Optimizing the k Hash Computations

**Note.** This paragraph was suggested by an LLM and has **not** been fully validated by a human.
Computing `k` independent hash functions is expensive. Instead, compute two hashes, `h1` and `h2`, and use `(h1 + i * h2) mod m` for the i-th value (double hashing, [Kirsch, Mitzenmacher](https://www.eecs.harvard.edu/~michaelm/postscripts/rsa2008.pdf)). This is claimed to preserve filter quality.

## Tasks

1. Implement `IFilter`, the in-memory representation of a Bloom filter.
2. Implement `IFilterBuilder`, which builds a serialized filter from a set of keys.
3. Implement `IFilterDeserializer`, which converts a serialized filter into an `IFilter`.

## References

* [Calculator for finding one parameter from the other three](https://hur.st/bloomfilter/)
* [Bloom filter in LevelDB](https://github.com/google/leveldb/blob/main/util/bloom.cc)
