# Heap Table

## Prerequisites

* [page](../page/readme.md)

---

You can already interpret a single data page. Now learn to work with multiple data pages, creating and deleting pages as needed.

You will often need to scan the entire table. Implement an iterator that returns tuples one at a time. Make sure it does not try to keep all data in memory.

## Vacuum

Rearrange tuples within each page to reclaim space. Remove any empty pages at the end of the file.

## Vacuum Full

Move tuples from the last pages to pages with smaller page numbers, where space is available.
This creates empty pages at the end of the file, allowing the file to be truncated with `Truncate`.

## Tasks

1. Copy your code from `page`.
2. Solve the task for a table consisting of a single page.
3. Add support for multiple pages.
4. Implement `Scan`.
