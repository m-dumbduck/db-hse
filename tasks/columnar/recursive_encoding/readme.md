# Recursive Compression

## Description

Compressing one column may produce another column, or even two. These can be compressed recursively.

## Finding a Good Encoding

Choose a maximum depth and recursively search for the best result. The algorithm is roughly:

* At depth 1, choose the best encoding. For this assignment, even trying each encoding on the entire array is acceptable.
* At greater depths, try all encodings at the current level. For each result, recursively search all resulting columns, then choose the best option.

Watch performance and memory usage. Although a fairly naive implementation can pass all tests, try to write an efficient solution.

## Sampling

Recursively compressing the entire array just to choose an encoding can be inefficient. You can search using a subset of the column instead. Think about, or look up, how to select a subset that represents the full data well enough.

## References

* [BtrBlocks: Efficient Columnar Compression for Data Lakes](https://www.cs.cit.tum.de/fileadmin/w00cfj/dis/papers/btrblocks.pdf)
