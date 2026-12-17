# View Equivalence of Schedules

Implement a check for view equivalence of **two schedules** using Herbrand semantics.
A schedule is a sequence of read and write operations from multiple transactions.

**Note.** This assignment has no practical application; its purpose is to reinforce your understanding of view equivalence.

## Interface

A schedule is represented by the following structure:

```cpp
struct Operation {
  enum class Type { kRead, kWrite };
  Type type;
  uint64_t transaction_id;
  std::string item;
};

using Schedule = std::vector<Operation>;
```

Each input schedule is guaranteed to satisfy these constraints:

* Within a transaction, reading an item precedes writing that item if both operations occur.
* A transaction reads each item at most once and writes each item at most once.
* Only `kRead` and `kWrite` occur; there are no commit or abort operations.

## Herbrand Semantics

Values are represented as formal terms. Each item `x` has an initial term `initial(x)`; different items have distinct initial terms.

For a schedule `s`, define the value of each operation as follows:

1. `H_s(r_i(x))` is the value of the last write to `x` preceding this read. If there has been no write, it is `initial(x)`.
2. `H_s(w_i(x)) = f_{i,x}(H_s(r_i(y_1)), ..., H_s(r_i(y_m)))`, where the arguments include all reads by transaction `i` performed in schedule `s` **before this write**. Reads after `w_i(x)` do not affect its term; different writes by the same transaction may have different argument sets.

Intuitively:

1. A read observes the most recent write.
2. A write computes its value using a rule parameterized by the transaction, the item, and the values the transaction has already read.

Fix the argument order by sorting the names of the read items in ascending order (`std::string::operator<`). Reordering reads does not change a write's term if its preceding read set and the values read remain the same.

## Equivalence Conditions

1. The sets of operations are identical.
2. Each operation has equal terms in the two schedules.
3. The final terms of all items used are equal. This can be viewed as appending a dummy transaction that reads every item.

This is Definition 3.9 in Weikum and Vossen, *Transactional Information Systems*, using the operation semantics from Definition 3.3. See the [Chapter 3 slides](https://db.in.tum.de/teaching/ss20/transactions/pdf/chapter3.pdf).
