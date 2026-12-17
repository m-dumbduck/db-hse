# Aggregations

## Description

Implement the class corresponding to the `Aggregation` operator. Its parameters are:

* A `child` node supplying tuples. Suppose it returns tuples with schema `(a, b, c, d, e)`.
* The grouping fields. Assume grouping uses the first fields of the input tuples. If there are zero grouping fields, aggregation is global across the entire table.
* The aggregates to compute. Assume the i-th aggregate uses the i-th input field after excluding the grouping fields.

## Aggregation State

Aggregate computation uses a separate interface with methods to:

* Add the next element.
* Return the final result.

## Implementation

Use a hash table mapping grouping keys to aggregation states. Once the input stream is exhausted,
start returning tuples from the hash table. Each output tuple must contain both the grouping fields
and their final aggregate values.
