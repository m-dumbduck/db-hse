# Shadow Paging

## Motivation

Atomicity is a natural requirement for transactions: either all changes are applied or none are.
After a successful commit, changes must also survive a crash; this property is called durability.

There are several ways to achieve these properties, including different policies for writing modified pages to disk.
In this assignment, use no-steal + force:

* **No-steal:** changes made by an uncommitted transaction are not evicted from memory to disk.
* **Force:** all transaction changes must be flushed to disk before commit is acknowledged.

Combining these properties leads to shadow paging.

## Shadow Paging

Instead of overwriting pages in place, store their new versions separately.
The root maps logical page numbers to physical page numbers. To commit changes, write the new page versions,
flush them to disk, and only then atomically replace the root. This is somewhat similar to persistent data structures.

If a crash happens before the root is replaced, a restart sees the old state. If the root has been replaced,
it sees the new state. Partially applied transactions are therefore never visible.

## Provided Components

`db/recovery/shadow_paging.h` provides `IShadowStorage`, a storage interface with these operations:

* `ReadPage` reads a page by physical page number.
* `WriteNewPage` writes a new page and returns its physical page number. Existing pages are unchanged.
* `Flush` guarantees that written pages have reached disk.
* `ReadRoot` returns the committed root.
* `AtomicWriteRoot` atomically replaces the root on disk. All pages referenced by it must already have been flushed.

## Tasks

Using this `ShadowStorage`, implement `MakeShadowPaging` and the `IShadowPaging` methods:

1. `Begin` starts a transaction from the current committed state.
2. `Read` reads a page by logical page number. A transaction must see its own changes.
3. `Write` stores a new page version in memory. Repeated writes to the same page use the latest value.
4. `Commit` writes modified pages to new physical pages, calls `Flush`, and atomically publishes the new root.
   Unmodified pages retain their physical page numbers. A commit with no changes simply ends the transaction.
5. `Abort` discards changes and ends the transaction.

Only one transaction may be active at a time. Calling `Begin` again, or calling `Read`, `Write`, `Commit`, or `Abort`
without an active transaction, must throw `std::runtime_error`.

The initial root defines the set of logical pages. Adding pages and reclaiming old physical versions are not required.
