# Tuple Serialization

`db` is a relational DBMS. In simple terms, it represents data as tables. Rows correspond to individual records (called "tuples" below), and columns correspond to fields in those records.

A record may have missing fields; such fields are considered to have the special value `null`.

In this assignment, implement tuple serialization and deserialization.
Use the following layout:

* Store information about which fields are `null` in a separate bitmask, using as few bytes as possible.
* Store all non-null values consecutively:
    * Serialize `int64` as 8 bytes.
    * Store a `string` as its length (4 bytes) followed by its bytes.

For example, a record (`a string, b int64, c int64, d string`) where `c` is `null` is stored as follows:

```
┌──────────────┬──────────┬─────────┬─────────┬──────────┬─────────┐
│ null_bitmask │ length a │ bytes a │ int64 b │ length d │ bytes d │
└──────────────┴──────────┴─────────┴─────────┴──────────┴─────────┘
```

**Note.** When using `std::variant` to represent data, passing the types of serialized values as an additional argument is redundant: the types can be obtained from `std::variant` itself. In practice, alternative data representations may require types to be passed separately.

## Tasks

1. Explore the `types` directory. Look at the tuple representation ([`tuple.h`](db/types/tuple.h)).
2. Implement serialization for `int64` and `string`.
3. Implement tuple serialization.

## Recommendations

* Do not use `reinterpret_cast`. Use `std::memcpy`, which is safe for [trivially copyable types](https://en.cppreference.com/w/cpp/types/is_trivially_copyable.html).

## Further Reading

* [Datum in PostgreSQL](https://github.com/postgres/postgres/blob/47932f3cdc4c221dbd9207cb21e63c862fedd189/src/include/postgres.h#L70)
* [Tuple construction in PostgreSQL](https://github.com/postgres/postgres/blob/47932f3cdc4c221dbd9207cb21e63c862fedd189/src/backend/access/common/heaptuple.c#L1117C1-L1117C16)
