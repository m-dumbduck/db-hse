# Encodings

In this assignment, implement compression and decompression of data represented as arrays of `int64_t`, using several encodings.

For convenience, you may assume that every array contains at least one element.

Values are also guaranteed not to reach extreme bounds. For example, all differences computed during encoding fit in `int64_t`.

## Run Length Encoding

Replace each run of equal consecutive values with the value and its occurrence count.

For example, `[2, 2, 2, 3, 3, 5, 3, 3, 3]` becomes `[(2, 3), (3, 2), (5, 1), (3, 3)]`.

## Dictionary Encoding

Store unique elements in a separate array and represent the original values as indexes into that array.

For example, `[7, 0, 2, 2, 7, 7, 2, 0]` becomes the arrays `[7, 0, 2]` and `[0, 1, 2, 2, 0, 0, 2, 1]`.

## Order Preserving Dictionary Encoding

This is dictionary encoding with an additional constraint: the array of unique values must be sorted in ascending order. You do not need to implement this encoding in this assignment.

## Frame-of-Reference Encoding

Store the minimum value separately. Replace each array value with its difference from the minimum.

For example, `[2, 2, 2, 3, 3, 5, 3, 3, 3]` becomes `[0, 0, 0, 1, 1, 3, 1, 1, 1]` with a separate minimum value of `2`.

## Delta Encoding

Store the zeroth element separately and replace every remaining element with its difference from the preceding element.

For example, `[10, 11, 12, 13, 14, 15]` becomes `[1, 1, 1, 1, 1]` with a separate value of `10`.

**Note.** What advantages or disadvantages would there be to storing that separate value inside the array of differences?

## Bit Packing

Find the minimum number of bits needed to represent every element. Write the result as a contiguous bit sequence, padding with zero bits to a whole number of bytes. To avoid producing extra values during decompression, explicitly store both the number of bits per element and the total element count.

You may assume all values are non-negative. If the user's data contains negative numbers, frame-of-reference encoding is typically applied before bit packing.

You may assume at least one value is greater than zero. For data containing only zeros, run length encoding would be more useful.
