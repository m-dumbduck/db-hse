# Expression Evaluation

## Query Plan

A query plan is provided in `plan/node.h`. In this assignment, it contains only these node types:

* `Scan`: already implemented. Reads the specified fields from every row of the underlying table.
* `Projection`: implement this operator. It accepts a stream of tuples, evaluates functions on them, possibly trivial ones, and returns tuples containing the results.

For simplicity, all tuples are guaranteed to contain only non-null values.

## Expressions

You must also implement expression evaluation. Expressions consist of these components:

* `Const`: a constant value, such as `20` in `a > 20`.
* `Variable`: a tuple field. For example, in `b > 20` with a table schema, or more precisely an input stream schema, of `(a, b, c)`, this node stores `1`.
* `Binary`: a function. Contains the operation and expression trees for its arguments. The system has no `bool` type, so functions such as `less` should return `0` for `false` and `1` for `true`.

You can traverse the expression tree for each tuple to obtain the result. Some of this logic is already implemented
in `Evaluate` in `execution/expression.cpp`. You do not have to use that function; for example, you could implement
a method that avoids traversing the tree for every tuple.

## Efficiency

The naive approach has substantial interpretation overhead. For an educational assignment, or a system unconcerned
with CPU usage, optimization is optional.

Notice, however, that the tested function accepts a query plan and returns a tuple stream.
You can try to implement something more efficient than naive interpretation without changing any interfaces.
