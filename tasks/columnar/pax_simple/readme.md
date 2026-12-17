# Columnar Layout

## Description

In this assignment, implement a columnar storage format. The resulting layout is known in academic literature as PAX (Partition Attributes Across).

## Structure

* Store values from the same column next to each other.
* Readers should fetch only the columns they need. Store metadata indicating where each column starts and ends. This assignment does not use compression, so storing the row and column counts would be sufficient. However, explicit offsets are recommended both for simpler implementation and for compressed data in the next version of this assignment.
* Also store each column's minimum and maximum values to support efficient prefiltering. For example, a filter for a specific day can skip files containing data from other days.
* To allow independent reads at a finer granularity, which can be useful for parallel file access, split columns into chunks and store them in row groups. Each row group contains one chunk from every column, all corresponding to the same table rows. Keep metadata together; otherwise, determining whether any data matches a simple filter would require many reads at different disk locations.

The resulting layout is approximately:

* `File = RowGroup0 RowGroup1 ... Metadata`
* `RowGroup = Column0 Column1 ...`
* `Metadata = ColumnCount RowGroupCount RowGroup0Metadata RowGroup1Metadata ...`
* `RowGroupMetadata = RowCount Column0Metadata Column1Metadata ...`
* `ColumnMetadata = Min Max Offset Length`
