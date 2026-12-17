# Adaptive Compression

## Description

Implement automatic selection of a good encoding. The search itself may be inefficient: for example, you can run every algorithm and choose the best result. This is allowed, but implementing at least a "scan the data and estimate the compressed size" approach is recommended over "compress the data and measure the result."

## Details

Remember that encodings may have restrictions. For example, we assumed bit packing could only be applied to non-negative values. If the data is unsuitable for an encoding, exclude it from consideration. The tests do not cover this, but it may cause problems in other assignments.
