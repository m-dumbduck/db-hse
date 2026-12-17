# SSTable

## Description

An SSTable (Sorted String Table) is an immutable collection of `(InternalKey, Value)` pairs stored in a file on disk. Common access patterns are:

* Reading a key range.
* Looking up a specific key.

The file may be very large, so the reader must access the required regions through `IFile::Read` without loading the entire table.

## Structure

* An array of offsets for locating a particular `(InternalKey, Value)` pair by index.
* The sorted `(InternalKey, Value)` pairs themselves.
* A Bloom filter or another structure that can sometimes avoid data reads for point queries. Do **not** use a Bloom filter in this assignment.

Looking up a value therefore works like binary search in an array. A static B+-tree would be a better layout, but do not implement one for this assignment.

## Tasks

1. Implement `ISSTableReader`, which supports key lookups. Since an SSTable can be large, use binary search to locate the required data.
2. Implement `ISSTableBuilder`, which accepts `(InternalKey, Value)` pairs and stores them in a suitable format.
3. Implement `ISSTableSerializer`. It must:
    * Interpret a file as an SSTable by creating an `ISSTableReader` that reads the file lazily.
    * Create an SSTable by creating an `ISStableBuilder` that writes data to the file.

## References

* [SSTable in LevelDB](https://github.com/google/leveldb/blob/main/include/leveldb/table.h)
* [LevelDB file format](https://github.com/google/leveldb/blob/main/doc/table_format.md)
