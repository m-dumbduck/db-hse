# Join

## Description

Implement two operators:

* `CrossJoin`: returns the Cartesian product of two tables, concatenating the tuples in every pair.
* `InnerJoin`: stores information about two tables and one join expression for each table. Returns concatenated tuples when their expression values are equal.

## Implementing Cross Join

There are two options:

* Read a stream from one table and create a fresh stream over the other table for each tuple.
* Materialize both tables, for example in memory, and track the current positions in them.

## Implementing Inner Join

**Do not implement Inner Join using Cross Join.**

Build a hash table for the left table, keyed by the join expression's value and storing the tuples with that key.
Then read tuples from the right table, compute each key, and return matches found in the hash table.
