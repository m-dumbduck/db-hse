# Sorting

## Description

The `Sort` operator contains:

* The input tuple stream to sort.
* The sort fields, each specifying:
    * A field index in the input tuple stream.
    * Whether to sort in ascending or descending order.

## Implementation

Read all tuples from the input stream, sort them, and return them one at a time to the parent operator.
