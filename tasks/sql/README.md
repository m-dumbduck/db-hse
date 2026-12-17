# SQL Queries

## Prerequisites

* The first lecture.
* The first seminar.
* Basic SQL syntax.

---

## Motivation

In this assignment, you will query a music service database, find collaborations between artists, compile yearly statistics, and rank tracks by stream counts. The catalog is based on a small [MusicBrainz](https://musicbrainz.org/) sample of hip-hop and R&B releases.

## Structure

![Music catalog schema](sql-schema.svg)

See `schema.sql` for the full description of the tables and indexes.

## Guarantees

* Artist names are unique.
* Track duration may be unknown (`NULL`); all other fields are always populated.
* Track and playlist titles do not have to be unique.

Queries run in read-only mode.

## Choosing a DBMS

You can use SQLite (Python's sqlite3 module) or PostgreSQL 17 (via Docker).
Choose one dialect for all queries.

## Tasks

1. Find all Future tracks released in 2015 on which he was the primary artist. Return the track ID (`track_id`), track title (`track_title`), release title (`release_title`), and release date (`released_at`). Sort by release date, then release ID and track ID, all in ascending order.

2. Find all Future tracks featuring Young Thug. Return the same columns and use the same sort order as in query 1.

3. Find all Future tracks without featured artists (other artists may be credited, as long as they are not featured). Use the same columns and sort order as in query 1.

4. For each year from 2014 through 2024, count Future's tracks, their total duration, and the tracks with unknown duration. Include only tracks on which he was the primary artist. Return the year (`year`), track count (`track_count`), total known duration in milliseconds (`known_duration_ms`), and number of tracks with unknown duration (`unknown_duration_count`). Sort by year, earliest first.

5. Find everyone who has recorded tracks with Future. For each artist, count their shared tracks, appearances as a featured artist on Future's tracks, and tracks on which Future was their featured artist. Return the artist ID (`artist_id`), artist name (`artist_name`), and these three counts in the same order (`shared_track_count`, `guest_on_future_count`, `future_guest_count`). Sort by shared track count, highest first, breaking ties by artist ID in ascending order.

6. Find all artists who have tracks with both Future and Young Thug. These may be separate tracks or one track featuring all of them. Exclude Future and Young Thug themselves. Return the artist ID and name, sorted by artist ID in ascending order.

7. Find all playlists containing the entire album "SUPER SLIMEY". Other tracks and duplicates are allowed. Return the playlist ID (`playlist_id`) and title (`playlist_title`), sorted by playlist ID in ascending order.

8. Find the top 3 tracks by US streams in 2024 separately for Future, Young Thug, and Metro Boomin. Include both primary and featured appearances. Include all tracks tied for a rank. Return the artist ID, artist name, track rank (`popularity_rank`), track ID, track title, and stream count (`streams`). Sort by artist ID, then rank and track ID, all in ascending order.

## Answer Format

Choose the dialect for the entire `queries.sql` file on its first line:

```sql
-- dialect: sqlite
```

or

```sql
-- dialect: postgres
```

The dialect marker must appear exactly once.

Write your queries between the existing markers:

```sql
-- query 1
SELECT ...;
-- end query 1
```

Do not change or remove the markers.

## Checking Your Answers

You need Python 3.11 or later. For SQLite, the bundled library must be version 3.30 or later:

```bash
python3 --version
python3 -c "import sqlite3; print(sqlite3.sqlite_version)"
```

For PostgreSQL, start the container first:

```bash
docker compose up -d --wait
```

The checking commands are the same for both dialects:

```bash
python3 checker.py queries.sql                   # all tasks
python3 checker.py queries.sql 8                 # task 8 only
python3 checker.py queries.sql 8 --seed 2025     # one dataset
```

By default, the checker uses the fixed seeds `17`, `101`, `2025`, and `424242`.

The public `checker.py` checks both the results and required SQL constructs. Each query is limited to
5 seconds in PostgreSQL or 20 million virtual machine steps in SQLite.

### Optional Query Plan Experiment

For task 1, compare filtering by a date range with extracting the year from the release date. Use the same seed
for both variants and check whether the date index is used:

```bash
python3 checker.py queries.sql 1 --seed 2025 --explain
```

After checking the answer, `--explain` prints the plan for a larger dataset. SQLite uses `EXPLAIN QUERY PLAN`
(look at `SCAN`, `SEARCH`, and temporary B-trees); PostgreSQL uses `EXPLAIN (ANALYZE, BUFFERS)`
(row counts, `loops`, and buffer accesses). You do not need to submit this experiment; there are no plan requirements.

### Troubleshooting

On failure, the checker prints the task number and seed. It saves the query,
expected and actual results, and a `database.sql` reproduction script for the selected DBMS in `.sql_diagnostics`.

For SQLite, open the diagnostics as follows:

```text
sqlite3 sql-debug.sqlite
sqlite> .read .sql_diagnostics/database.sql
sqlite> .read .sql_diagnostics/query.sql
```

For PostgreSQL, load the saved database and query into the running container:

```bash
docker compose exec -T postgres psql -U hse -d sql < .sql_diagnostics/database.sql
docker compose exec -T postgres psql -U hse -d sql < .sql_diagnostics/query.sql
```

If you started PostgreSQL, stop the container when finished:

```bash
docker compose down
```

## References

### PostgreSQL

* [The SQL Language](https://www.postgresql.org/docs/17/sql.html).
* [Window Functions](https://www.postgresql.org/docs/17/tutorial-window.html).
* [Generating Series and generate_series](https://www.postgresql.org/docs/17/functions-srf.html).
* [Reading Query Plans with EXPLAIN](https://www.postgresql.org/docs/17/using-explain.html).

### SQLite

* [SQL Language](https://www.sqlite.org/lang.html).
* [Window Functions](https://www.sqlite.org/windowfunctions.html).
* [Recursive CTEs for Generating Series](https://www.sqlite.org/lang_with.html).
* [Reading Query Plans with EXPLAIN QUERY PLAN](https://www.sqlite.org/eqp.html).
