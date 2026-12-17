#!/usr/bin/env python3

import argparse
import collections
import csv
import io
import os
import random
import re
import secrets
import shutil
import sqlite3
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


TASKS = tuple(range(1, 9))
DIALECTS = ("sqlite", "postgres")
FIXED_SEEDS = (17, 101, 2025, 424242)
EXPECTED_COLUMNS = {
    1: ("track_id", "track_title", "release_title", "released_at"),
    2: ("track_id", "track_title", "release_title", "released_at"),
    3: ("track_id", "track_title", "release_title", "released_at"),
    4: ("year", "track_count", "known_duration_ms", "unknown_duration_count"),
    5: (
        "artist_id",
        "artist_name",
        "shared_track_count",
        "guest_on_future_count",
        "future_guest_count",
    ),
    6: ("artist_id", "artist_name"),
    7: ("playlist_id", "playlist_title"),
    8: (
        "artist_id",
        "artist_name",
        "popularity_rank",
        "track_id",
        "track_title",
        "streams",
    ),
}
REQUIRED_FEATURES = {
    4: (("FILTER", r"\bfilter\s*\("),),
    5: (("FILTER", r"\bfilter\s*\("),),
    6: (("INTERSECT", r"\bintersect\b"),),
    8: (("DENSE_RANK", r"\bdense_rank\s*\("),),
}
DIALECT_REQUIRED_FEATURES = {
    "postgres": {4: (("generate_series", r"\bgenerate_series\s*\("),)},
    "sqlite": {4: (("WITH RECURSIVE", r"\bwith\s+recursive\b"),)},
}
NULL_MARKER = "__SQL_NULL__"
QUERY_TIMEOUT_SECONDS = 5
EXPLAIN_TIMEOUT_SECONDS = 30
MIN_SQLITE_VERSION = (3, 30, 0)
SQLITE_PROGRESS_INTERVAL = 10_000
SQLITE_VM_STEP_LIMIT = 20_000_000

Dialect = str
HEADER_RE = re.compile(r"^\s*--\s*query\s+([1-8])\s*$", re.IGNORECASE)
FOOTER_RE = re.compile(r"^\s*--\s*end\s+query\s+([1-8])\s*$", re.IGNORECASE)
DIALECT_RE = re.compile(r"^\s*--\s*dialect\s*:\s*(sqlite|postgres)\s*$", re.IGNORECASE)
DOLLAR_QUOTE_RE = re.compile(r"\$(?:[A-Za-z_][A-Za-z0-9_]*)?\$")


@dataclass
class Dataset:
    artists: List[Tuple]
    releases: List[Tuple]
    tracks: List[Tuple]
    track_artists: List[Tuple]
    daily_streams: List[Tuple]
    playlists: List[Tuple]
    playlist_tracks: List[Tuple]


class CheckFailure(Exception):
    def __init__(self, task: int, seed: int, message: str):
        super().__init__(message)
        self.task = task
        self.seed = seed


class ExplainFailure(Exception):
    def __init__(self, task: int, seed: int, message: str):
        super().__init__(message)
        self.task = task
        self.seed = seed


class PostgresUnavailable(Exception):
    pass


class SQLiteUnavailable(Exception):
    pass


def generate_dataset(seed: int) -> Dataset:
    rng = random.Random(seed)

    # The anchor rows are a small, course-oriented snapshot of MusicBrainz data.
    # Stream counts and playlists are synthetic.
    artists = [
        (1, "Future"),
        (2, "Young Thug"),
        (3, "Metro Boomin"),
        (4, "Drake"),
        (5, "Gunna"),
        (6, "Travis Scott"),
        (7, "The Weeknd"),
        (8, "Rihanna"),
        (9, "Offset"),
        (10, "Lil Uzi Vert"),
        (11, "Kendrick Lamar"),
        (12, "Playboi Carti"),
        (13, "J. Cole"),
        (14, "Chris Brown"),
        (15, "No Credits"),
    ]
    releases = [
        (1, "Beast Mode", "2015-01-15"),
        (2, "56 Nights", "2015-03-21"),
        (3, "DS2", "2015-07-17"),
        (4, "What a Time to Be Alive", "2015-09-20"),
        (5, "EVOL", "2016-02-06"),
        (6, "FUTURE", "2017-02-17"),
        (7, "HNDRXX", "2017-02-24"),
        (8, "SUPER SLIMEY", "2017-10-20"),
        (9, "The Wizrd", "2019-01-18"),
        (10, "So Much Fun", "2019-08-16"),
        (11, "High Off Life", "2020-05-15"),
        (12, "Punk", "2021-10-15"),
        (13, "Heroes & Villains", "2022-12-02"),
        (14, "WE DON'T TRUST YOU", "2024-03-22"),
        (15, "Null Duration Session", "2018-07-06"),
        (16, "Same Day Session", "2015-07-17"),
    ]
    tracks = [
        (95, 16, "Same Day Feature", 201000),
        (96, 16, "Same Day Primary", 198000),
        (97, 3, "Earlier Release Feature", 203000),
        (101, 1, "Real Sisters", 234000),
        (102, 1, "Peacoat", None),
        (103, 1, "Lay Up", 160000),
        (104, 2, "March Madness", 245000),
        (105, 2, "56 Nights", 227000),
        (106, 3, "Thought It Was a Drought", 264000),
        (107, 3, "I Serve the Base", 188000),
        (108, 3, "Where Ya At", 207000),
        (109, 3, "Stick Talk", 174000),
        (110, 3, "Rich $ex", 239000),
        (111, 4, "Digital Dash", 231000),
        (112, 4, "Jumpman", 205000),
        (113, 4, "Diamonds Dancing", 314000),
        (114, 4, "Jersey", 188000),
        (115, 5, "Low Life", 313000),
        (116, 5, "Wicked", 173000),
        (117, 6, "Mask Off", 204000),
        (118, 6, "Draco", 225000),
        (119, 7, "My Collection", None),
        (120, 7, "Comin' Out Strong", 254000),
        (121, 7, "Relationship", 222000),
        (122, 7, "Selfish", 251000),
        (123, 8, "No Cap", 144000),
        (124, 8, "Three", 159000),
        (125, 8, "All da Smoke", 204000),
        (126, 8, "200", 146000),
        (127, 8, "Cruise Ship", 166000),
        (128, 8, "Patek Water", 189000),
        (129, 8, "Feed Me Dope", 166000),
        (130, 8, "Drip on Me", 199000),
        (131, 8, "Real Love", 242000),
        (132, 8, "4 da Gang", 187000),
        (133, 8, "Killed Before", 220000),
        (134, 8, "Mink Flow", 178000),
        (135, 8, "Group Home", 242000),
        (136, 9, "Unicorn Purp", 244000),
        (137, 9, "First Off", 229000),
        (138, 10, "Sup Mate", 238000),
        (139, 10, "Hot", 193000),
        (140, 10, "The London", 200000),
        (141, 11, "Harlem Shake", 148000),
        (142, 11, "Life Is Good", 238000),
        (143, 11, "Solitaires", 206000),
        (144, 12, "Peepin Out the Window", 218000),
        (145, 12, "Livin It Up", 210000),
        (146, 13, "Superhero", 182000),
        (147, 13, "Trance", 194000),
        (148, 14, "Like That", 267000),
        (149, 14, "Type Shit", 228000),
        (150, 14, "Young Metro", 205000),
        (151, 15, "Unknown Length", None),
    ]
    track_artists = [
        (95, 1, "primary"),
        (95, 2, "featured"),
        (96, 1, "primary"),
        (96, 3, "primary"),
        (97, 1, "primary"),
        (97, 2, "featured"),
        *[(track_id, 1, "primary") for track_id in range(101, 111)],
        (108, 4, "featured"),
        (111, 1, "primary"),
        (111, 4, "primary"),
        (112, 1, "primary"),
        (112, 4, "primary"),
        (113, 1, "primary"),
        (113, 4, "primary"),
        (114, 1, "primary"),
        (115, 1, "primary"),
        (115, 7, "featured"),
        (116, 1, "primary"),
        (117, 1, "primary"),
        (118, 1, "primary"),
        (119, 1, "primary"),
        (120, 1, "primary"),
        (120, 7, "featured"),
        (121, 1, "primary"),
        (121, 2, "featured"),
        (122, 1, "primary"),
        (122, 8, "featured"),
        (123, 1, "primary"),
        (123, 2, "primary"),
        (124, 1, "primary"),
        (124, 2, "primary"),
        (125, 1, "primary"),
        (125, 2, "primary"),
        (126, 1, "primary"),
        (126, 2, "primary"),
        (127, 2, "primary"),
        (128, 1, "primary"),
        (128, 2, "primary"),
        (128, 9, "featured"),
        (129, 1, "primary"),
        (130, 1, "primary"),
        (130, 2, "primary"),
        (131, 1, "primary"),
        (131, 2, "primary"),
        (132, 1, "primary"),
        (133, 2, "primary"),
        (134, 1, "primary"),
        (134, 2, "primary"),
        (135, 1, "primary"),
        (135, 2, "primary"),
        (136, 1, "primary"),
        (136, 2, "featured"),
        (136, 5, "featured"),
        (137, 1, "primary"),
        (137, 6, "featured"),
        (138, 2, "primary"),
        (138, 1, "featured"),
        (139, 2, "primary"),
        (139, 5, "featured"),
        (140, 2, "primary"),
        (140, 6, "featured"),
        (140, 13, "featured"),
        (141, 1, "primary"),
        (141, 2, "featured"),
        (142, 1, "primary"),
        (142, 4, "featured"),
        (143, 1, "primary"),
        (143, 6, "featured"),
        (144, 2, "primary"),
        (144, 1, "featured"),
        (145, 2, "primary"),
        (146, 3, "primary"),
        (146, 1, "featured"),
        (146, 14, "featured"),
        (147, 3, "primary"),
        (147, 2, "featured"),
        (147, 6, "featured"),
        (148, 1, "primary"),
        (148, 3, "primary"),
        (148, 11, "featured"),
        (149, 1, "primary"),
        (149, 3, "primary"),
        (149, 6, "featured"),
        (149, 12, "featured"),
        (150, 1, "primary"),
        (150, 3, "primary"),
        (150, 7, "featured"),
        (151, 1, "primary"),
    ]

    generated_year = 2014 + seed % 11
    generated_artist_name = f"Generated Artist {seed % 997}"
    artists.extend(
        [
            (100, generated_artist_name),
            (101, f"Generated Host {seed % 991}"),
        ]
    )
    releases.append((900, f"Generated Release {seed % 983}", f"{generated_year}-06-15"))
    tracks.extend(
        [
            (
                900,
                900,
                f"Generated Future Track {seed % 977}",
                None if seed % 2 else 181000,
            ),
            (901, 900, f"Generated Thug Track {seed % 971}", 175000),
            (902, 900, "Mask Off", 190000),
            (903, 900, f"Generated Guest Track {seed % 967}", 202000),
        ]
    )
    track_artists.extend(
        [
            (900, 1, "primary"),
            (900, 100, "featured"),
            (901, 2, "primary"),
            (901, 100, "featured"),
            (902, 101, "primary"),
            (903, 101, "primary"),
            (903, 1, "featured"),
        ]
    )

    daily_streams = []

    def add_us_streams(track_id: int, total: int) -> None:
        first = total // 2
        daily_streams.extend(
            [
                (track_id, "2024-01-01", "US", first),
                (track_id, "2024-12-31", "US", total - first),
            ]
        )

    stream_totals = {
        117: 1600,
        121: 1300,
        123: 1200,
        124: 1200,
        136: 900,
        137: 800,
        138: 1500,
        141: 1300,
        142: 700,
        143: 600,
        146: 2000,
        147: 0,
        148: 2000,
        149: 1800,
        150: 1800,
        900: 100 + seed % 50,
    }
    for track_id, total in stream_totals.items():
        add_us_streams(track_id, total)

    daily_streams.extend(
        [
            (117, "2024-06-01", "CA", 1000000),
            (121, "2023-12-31", "US", 1000000),
            (123, "2025-01-01", "US", 1000000),
            (150, "2024-06-01", "GB", 1000000),
        ]
    )

    playlists = [
        (1, "All Slime"),
        (2, "All Slime Twice"),
        (3, "Almost Slime"),
        (4, "Future Essentials"),
        (5, "Empty"),
        (6, "All Slime"),
        (7, "Repeated Slime"),
        (100, f"Seed Complete {seed}"),
        (101, f"Seed Incomplete {seed}"),
    ]
    super_slimey_tracks = list(range(123, 136))
    playlist_tracks = []
    position = 1
    for track_id in super_slimey_tracks:
        playlist_tracks.append((1, position, track_id))
        position += 1
    playlist_tracks.append((1, position, 117))

    playlist_tracks.append((2, 1, 123))
    playlist_tracks.append((2, 2, 123))
    for position, track_id in enumerate(super_slimey_tracks[1:], start=3):
        playlist_tracks.append((2, position, track_id))

    for position, track_id in enumerate(super_slimey_tracks[:-1], start=1):
        playlist_tracks.append((3, position, track_id))
    for position, track_id in enumerate((117, 121, 136, 141, 148), start=1):
        playlist_tracks.append((4, position, track_id))
    for position, track_id in enumerate(super_slimey_tracks[:5], start=1):
        playlist_tracks.append((6, position, track_id))
    for position, track_id in enumerate(super_slimey_tracks[:-1], start=1):
        playlist_tracks.append((7, position, track_id))
    playlist_tracks.append((7, len(super_slimey_tracks), super_slimey_tracks[0]))

    seeded_order = super_slimey_tracks[:]
    rng.shuffle(seeded_order)
    for position, track_id in enumerate(seeded_order, start=1):
        playlist_tracks.append((100, position, track_id))
    for position, track_id in enumerate(seeded_order[:-1], start=1):
        playlist_tracks.append((101, position, track_id))

    for rows in (
        artists,
        releases,
        tracks,
        track_artists,
        daily_streams,
        playlists,
        playlist_tracks,
    ):
        rng.shuffle(rows)

    return Dataset(
        artists=artists,
        releases=releases,
        tracks=tracks,
        track_artists=track_artists,
        daily_streams=daily_streams,
        playlists=playlists,
        playlist_tracks=playlist_tracks,
    )


def quote_identifier(identifier: str) -> str:
    if not re.fullmatch(r"[a-z][a-z0-9_]*", identifier):
        raise ValueError(f"Unsafe SQL identifier: {identifier}")
    return f'"{identifier}"'


def quote_value(value) -> str:
    if value is None:
        return "NULL"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, str):
        return "'" + value.replace("'", "''") + "'"
    raise TypeError(f"Unsupported SQL value: {value!r}")


def insert_sql(table: str, rows: Sequence[Tuple]) -> str:
    values = ",\n".join(
        "(" + ", ".join(quote_value(value) for value in row) + ")" for row in rows
    )
    return f"INSERT INTO {quote_identifier(table)} VALUES\n{values};"


def dataset_sql(dataset: Dataset) -> str:
    schema = (
        Path(__file__).resolve().with_name("schema.sql").read_text(encoding="utf-8")
    )
    inserts = [
        insert_sql("artist", dataset.artists),
        insert_sql("music_release", dataset.releases),
        insert_sql("track", dataset.tracks),
        insert_sql("track_artist", dataset.track_artists),
        insert_sql("daily_stream", dataset.daily_streams),
        insert_sql("playlist", dataset.playlists),
        insert_sql("playlist_track", dataset.playlist_tracks),
    ]
    return schema.rstrip() + "\n\n" + "\n\n".join(inserts) + "\n"


def compose_psql(
    sql: str,
    *,
    csv_output: bool = False,
    pgoptions: Optional[str] = None,
    username: str = "hse",
    as_command: bool = False,
    timeout_seconds: int = QUERY_TIMEOUT_SECONDS + 10,
) -> str:
    environment = None
    if os.environ.get("SQL_NATIVE_POSTGRES") == "1":
        command = []
        environment = os.environ.copy()
        if pgoptions is not None:
            environment["PGOPTIONS"] = pgoptions
    else:
        compose_path = Path(__file__).resolve().with_name("compose.yaml")
        command = ["docker", "compose", "-f", str(compose_path), "exec", "-T"]
        if pgoptions is not None:
            command.extend(("-e", f"PGOPTIONS={pgoptions}"))
        command.append("postgres")
    command.extend(
        (
            "psql",
            "-X",
            "--no-psqlrc",
            "--quiet",
            "--set=ON_ERROR_STOP=1",
            f"--username={username}",
            "--dbname=sql",
        )
    )
    if csv_output:
        command.extend(("--csv", f"--pset=null={NULL_MARKER}"))
    if as_command:
        command.extend(("--command", sql))

    try:
        result = subprocess.run(
            command,
            env=environment,
            input=None if as_command else sql,
            check=False,
            capture_output=True,
            text=True,
            timeout=timeout_seconds,
        )
    except FileNotFoundError as error:
        raise PostgresUnavailable(f"{command[0]} command not found") from error
    except subprocess.TimeoutExpired as error:
        raise RuntimeError("psql timed out") from error

    if result.returncode != 0:
        message = result.stderr.strip() or result.stdout.strip()
        raise RuntimeError(message or f"psql exited with code {result.returncode}")
    return result.stdout


def check_postgres() -> None:
    try:
        compose_psql("SELECT 1;")
    except (PostgresUnavailable, RuntimeError) as error:
        raise PostgresUnavailable(
            "PostgreSQL is unavailable. Run `docker compose up -d --wait` "
            f"in the task directory. Details: {error}"
        ) from error


def create_sandbox(dataset: Dataset) -> Tuple[str, str]:
    suffix = f"{os.getpid()}_{secrets.token_hex(4)}"
    schema = f"sql_{suffix}"
    role = f"sql_reader_{suffix}"
    schema_identifier = quote_identifier(schema)
    role_identifier = quote_identifier(role)
    setup = f"""
BEGIN;
CREATE SCHEMA {schema_identifier};
SET LOCAL search_path TO {schema_identifier}, pg_catalog;
{dataset_sql(dataset)}
CREATE ROLE {role_identifier} LOGIN;
GRANT USAGE ON SCHEMA {schema_identifier} TO {role_identifier};
GRANT SELECT ON ALL TABLES IN SCHEMA {schema_identifier} TO {role_identifier};
COMMIT;
"""
    try:
        compose_psql(setup)
    except RuntimeError:
        cleanup_sandbox(schema, role, suppress_errors=True)
        raise
    return schema, role


def cleanup_sandbox(schema: str, role: str, *, suppress_errors: bool = False) -> None:
    cleanup = f"""
DROP SCHEMA IF EXISTS {quote_identifier(schema)} CASCADE;
DROP ROLE IF EXISTS {quote_identifier(role)};
"""
    try:
        compose_psql(cleanup)
    except (PostgresUnavailable, RuntimeError) as error:
        if not suppress_errors:
            raise PostgresUnavailable(
                f"failed to remove temporary schema {schema} and role {role}: {error}"
            ) from error


def execute_query(
    query: str, schema: str, role: str
) -> Tuple[Tuple[str, ...], List[Tuple]]:
    pgoptions = " ".join(
        (
            "-cdefault_transaction_read_only=on",
            f"-cstatement_timeout={QUERY_TIMEOUT_SECONDS * 1000}",
            f"-csearch_path={schema},pg_catalog",
        )
    )
    output = compose_psql(
        query,
        csv_output=True,
        pgoptions=pgoptions,
        username=role,
        as_command=True,
    )
    rows = list(csv.reader(io.StringIO(output)))
    if not rows:
        raise ValueError("query did not return a result set")
    columns = tuple(rows[0])
    return columns, [tuple(row) for row in rows[1:]]


def add_explain_fixture(schema: str) -> None:
    setup = f"""
SET search_path TO {quote_identifier(schema)}, pg_catalog;

INSERT INTO artist (id, name)
SELECT id, 'Synthetic Artist ' || id
FROM generate_series(10000, 10499) AS generated(id);

INSERT INTO music_release (id, title, released_at)
SELECT
    id,
    'Synthetic Release ' || id,
    make_date(
        2014 + MOD(id, 11),
        1 + MOD(id, 12),
        1 + MOD(id, 28)
    )
FROM generate_series(10000, 10499) AS generated(id);

INSERT INTO track (id, release_id, title, duration_ms)
SELECT
    id,
    10000 + MOD(id, 500),
    'Synthetic Track ' || id,
    CASE WHEN MOD(id, 17) = 0 THEN NULL ELSE 120000 + MOD(id * 97, 240000) END
FROM generate_series(10000, 19999) AS generated(id);

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 10000 + MOD(id, 500), 'primary'
FROM generate_series(10000, 19999) AS generated(id);

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 1, 'primary'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 4) = 0;

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 1, 'featured'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 40) = 1;

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 2, 'featured'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 12) = 0;

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 2, 'primary'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 12) = 4 OR MOD(id, 40) = 1;

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 3, 'primary'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 17) = 0;

INSERT INTO track_artist (track_id, artist_id, role)
SELECT id, 10000 + MOD(id + 1, 500), 'featured'
FROM generate_series(10000, 19999) AS generated(id)
WHERE MOD(id, 20) = 8;

INSERT INTO daily_stream (track_id, day, country_code, streams)
SELECT
    track.id,
    day::DATE,
    country.code,
    1 + MOD(track.id * 37 + EXTRACT(MONTH FROM day)::INTEGER * 17, 1000)
FROM track
CROSS JOIN generate_series(
    DATE '2024-01-01',
    DATE '2024-12-01',
    INTERVAL '1 month'
) AS generated(day)
CROSS JOIN (
    VALUES ('US'), ('CA')
) AS country(code)
ON CONFLICT DO NOTHING;

INSERT INTO daily_stream (track_id, day, country_code, streams)
SELECT track.id, outside_period.day, 'US', 1000000
FROM track
CROSS JOIN (VALUES (DATE '2023-12-31'), (DATE '2025-01-01')) AS outside_period(day)
ON CONFLICT DO NOTHING;

INSERT INTO playlist (id, title)
SELECT id, 'Explain Playlist ' || id
FROM generate_series(10000, 11999) AS generated(id);

WITH numbered_tracks AS (
    SELECT
        id,
        ROW_NUMBER() OVER (ORDER BY id) AS number,
        COUNT(*) OVER () AS total
    FROM track
)
INSERT INTO playlist_track (playlist_id, position, track_id)
SELECT
    playlist_id,
    position,
    numbered_tracks.id
FROM generate_series(10000, 11999) AS playlists(playlist_id)
CROSS JOIN generate_series(1, 20) AS positions(position)
JOIN numbered_tracks
  ON numbered_tracks.number =
     MOD(playlist_id * 31 + position * 17, numbered_tracks.total) + 1;

ANALYZE artist, music_release, track, track_artist, daily_stream, playlist, playlist_track;
"""
    compose_psql(setup, timeout_seconds=EXPLAIN_TIMEOUT_SECONDS)


def explain_query(query: str, schema: str, role: str) -> str:
    pgoptions = " ".join(
        (
            "-cdefault_transaction_read_only=on",
            f"-cstatement_timeout={EXPLAIN_TIMEOUT_SECONDS * 1000}",
            f"-csearch_path={schema},pg_catalog",
            "-cjit=off",
            "-cmax_parallel_workers_per_gather=0",
            "-cwork_mem=64MB",
        )
    )
    explain = "EXPLAIN (ANALYZE, BUFFERS, TIMING OFF, SUMMARY OFF)\n" + query + ";"
    return compose_psql(
        explain,
        pgoptions=pgoptions,
        username=role,
        as_command=True,
        timeout_seconds=EXPLAIN_TIMEOUT_SECONDS + 10,
    )


SQLITE_ALLOWED_ACTIONS = frozenset(
    (
        sqlite3.SQLITE_FUNCTION,
        sqlite3.SQLITE_READ,
        sqlite3.SQLITE_RECURSIVE,
        sqlite3.SQLITE_SELECT,
    )
)


def sqlite_authorizer(
    action_code: int,
    parameter_1: Optional[str],
    parameter_2: Optional[str],
    _database_name: Optional[str],
    _trigger_name: Optional[str],
) -> int:
    if action_code not in SQLITE_ALLOWED_ACTIONS:
        return sqlite3.SQLITE_DENY
    if action_code == sqlite3.SQLITE_FUNCTION:
        function_name = (parameter_2 or parameter_1 or "").lower()
        if function_name == "load_extension":
            return sqlite3.SQLITE_DENY
    return sqlite3.SQLITE_OK


def check_sqlite() -> None:
    if sqlite3.sqlite_version_info < MIN_SQLITE_VERSION:
        required = ".".join(str(part) for part in MIN_SQLITE_VERSION)
        raise SQLiteUnavailable(
            f"SQLite {required} or newer is required; found {sqlite3.sqlite_version}"
        )


def set_sqlite_read_only(connection: sqlite3.Connection, enabled: bool) -> None:
    connection.set_authorizer(None)
    connection.execute(f"PRAGMA query_only = {'ON' if enabled else 'OFF'}")
    if enabled:
        connection.set_authorizer(sqlite_authorizer)


def create_sqlite_sandbox(dataset: Dataset) -> sqlite3.Connection:
    connection = sqlite3.connect(":memory:")
    try:
        connection.execute("PRAGMA foreign_keys = ON")
        if hasattr(connection, "enable_load_extension"):
            connection.enable_load_extension(False)
        connection.executescript(dataset_sql(dataset))
        connection.commit()
        set_sqlite_read_only(connection, True)
    except (sqlite3.Error, OSError) as error:
        connection.close()
        raise SQLiteUnavailable(
            f"failed to prepare temporary SQLite database: {error}"
        ) from error
    return connection


def execute_sqlite_query(
    query: str, connection: sqlite3.Connection
) -> Tuple[Tuple[str, ...], List[Tuple]]:
    executed_steps = 0
    step_limit_exceeded = False

    def progress_handler() -> int:
        nonlocal executed_steps, step_limit_exceeded
        executed_steps += SQLITE_PROGRESS_INTERVAL
        step_limit_exceeded = executed_steps > SQLITE_VM_STEP_LIMIT
        return int(step_limit_exceeded)

    connection.set_progress_handler(progress_handler, SQLITE_PROGRESS_INTERVAL)
    try:
        cursor = connection.execute(query)
        if cursor.description is None:
            raise ValueError("query did not return a result set")
        columns = tuple(column[0] for column in cursor.description)
        rows = [
            tuple(NULL_MARKER if value is None else str(value) for value in row)
            for row in cursor.fetchall()
        ]
    except sqlite3.Error as error:
        if step_limit_exceeded:
            raise RuntimeError(
                f"query exceeded the SQLite step limit ({SQLITE_VM_STEP_LIMIT})"
            ) from error
        raise RuntimeError(str(error)) from error
    finally:
        connection.set_progress_handler(None, 0)
    return columns, rows


def add_sqlite_explain_fixture(connection: sqlite3.Connection) -> None:
    set_sqlite_read_only(connection, False)
    try:
        with connection:
            connection.executemany(
                "INSERT INTO artist (id, name) VALUES (?, ?)",
                (
                    (artist_id, f"Synthetic Artist {artist_id}")
                    for artist_id in range(10000, 10200)
                ),
            )
            connection.executemany(
                """
INSERT INTO music_release (id, title, released_at)
VALUES (?, ?, ?)
""",
                (
                    (
                        release_id,
                        f"Synthetic Release {release_id}",
                        (
                            f"{2014 + release_id % 11:04d}-"
                            f"{1 + release_id % 12:02d}-"
                            f"{1 + release_id % 28:02d}"
                        ),
                    )
                    for release_id in range(10000, 10200)
                ),
            )
            connection.executemany(
                """
INSERT INTO track (id, release_id, title, duration_ms)
VALUES (?, ?, ?, ?)
""",
                (
                    (
                        track_id,
                        10000 + track_id % 200,
                        f"Synthetic Track {track_id}",
                        None if track_id % 17 == 0 else 120000 + track_id * 97 % 240000,
                    )
                    for track_id in range(10000, 14000)
                ),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, ?, 'primary')
""",
                (
                    (track_id, 10000 + track_id % 200)
                    for track_id in range(10000, 14000)
                ),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, 1, 'primary')
""",
                ((track_id,) for track_id in range(10000, 14000) if track_id % 4 == 0),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, 1, 'featured')
""",
                ((track_id,) for track_id in range(10000, 14000) if track_id % 40 == 1),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, 2, 'featured')
""",
                ((track_id,) for track_id in range(10000, 14000) if track_id % 12 == 0),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, 2, 'primary')
""",
                (
                    (track_id,)
                    for track_id in range(10000, 14000)
                    if track_id % 12 == 4 or track_id % 40 == 1
                ),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, 3, 'primary')
""",
                ((track_id,) for track_id in range(10000, 14000) if track_id % 17 == 0),
            )
            connection.executemany(
                """
INSERT INTO track_artist (track_id, artist_id, role)
VALUES (?, ?, 'featured')
""",
                (
                    (track_id, 10000 + (track_id + 1) % 200)
                    for track_id in range(10000, 14000)
                    if track_id % 20 == 8
                ),
            )
            connection.executemany(
                """
INSERT INTO daily_stream (track_id, day, country_code, streams)
VALUES (?, ?, ?, ?)
""",
                (
                    (
                        track_id,
                        f"2024-{month:02d}-01",
                        country,
                        1 + (track_id * 37 + month * 17) % 1000,
                    )
                    for track_id in range(10000, 14000)
                    for month in range(1, 13)
                    for country in ("US", "CA")
                ),
            )
            connection.executemany(
                "INSERT INTO playlist (id, title) VALUES (?, ?)",
                (
                    (playlist_id, f"Explain Playlist {playlist_id}")
                    for playlist_id in range(10000, 10500)
                ),
            )
            connection.executemany(
                """
INSERT INTO playlist_track (playlist_id, position, track_id)
VALUES (?, ?, ?)
""",
                (
                    (
                        playlist_id,
                        position,
                        10000 + (playlist_id * 31 + position * 17) % 4000,
                    )
                    for playlist_id in range(10000, 10500)
                    for position in range(1, 21)
                ),
            )
            for table in (
                "artist",
                "music_release",
                "track",
                "track_artist",
                "daily_stream",
                "playlist",
                "playlist_track",
            ):
                connection.execute(f"ANALYZE {quote_identifier(table)}")
    finally:
        set_sqlite_read_only(connection, True)


def explain_sqlite_query(query: str, connection: sqlite3.Connection) -> str:
    columns, rows = execute_sqlite_query("EXPLAIN QUERY PLAN\n" + query, connection)
    lines = [" | ".join(columns)]
    lines.extend(" | ".join(row) for row in rows)
    return "\n".join(lines)


class PostgresSandbox:
    def __init__(self, schema: str, role: str):
        self.schema = schema
        self.role = role

    def execute(self, query: str) -> Tuple[Tuple[str, ...], List[Tuple]]:
        return execute_query(query, self.schema, self.role)

    def explain(self, query: str) -> str:
        add_explain_fixture(self.schema)
        return explain_query(query, self.schema, self.role)

    def close(self) -> None:
        cleanup_sandbox(self.schema, self.role)


class SQLiteSandbox:
    def __init__(self, connection: sqlite3.Connection):
        self.connection = connection

    def execute(self, query: str) -> Tuple[Tuple[str, ...], List[Tuple]]:
        return execute_sqlite_query(query, self.connection)

    def explain(self, query: str) -> str:
        add_sqlite_explain_fixture(self.connection)
        return explain_sqlite_query(query, self.connection)

    def close(self) -> None:
        self.connection.close()


def open_sandbox(dialect: Dialect, dataset: Dataset):
    if dialect == "sqlite":
        return SQLiteSandbox(create_sqlite_sandbox(dataset))
    try:
        schema, role = create_sandbox(dataset)
    except RuntimeError as error:
        raise PostgresUnavailable(
            f"failed to prepare test schema: {error}"
        ) from error
    return PostgresSandbox(schema, role)


def dataset_indexes(dataset: Dataset) -> Dict[str, Dict]:
    return {
        "artists": {row[0]: row for row in dataset.artists},
        "artists_by_name": {row[1]: row[0] for row in dataset.artists},
        "releases": {row[0]: row for row in dataset.releases},
        "tracks": {row[0]: row for row in dataset.tracks},
    }


def credits_by_track(dataset: Dataset) -> Dict[int, Dict[int, str]]:
    result = collections.defaultdict(dict)
    for track_id, artist_id, role in dataset.track_artists:
        result[track_id][artist_id] = role
    return result


def expected_answer(task: int, dataset: Dataset) -> List[Tuple]:
    indexes = dataset_indexes(dataset)
    artists = indexes["artists"]
    artists_by_name = indexes["artists_by_name"]
    releases = indexes["releases"]
    tracks = indexes["tracks"]
    credits = credits_by_track(dataset)

    future_id = artists_by_name["Future"]
    young_thug_id = artists_by_name["Young Thug"]

    def track_result(track_id: int) -> Tuple:
        _, release_id, title, _ = tracks[track_id]
        _, release_title, released_at = releases[release_id]
        return track_id, title, release_title, released_at

    def track_sort_key(track_id: int) -> Tuple:
        release_id = tracks[track_id][1]
        return releases[release_id][2], release_id, track_id

    if task == 1:
        matching = [
            track_id
            for track_id, release_id, _, _ in dataset.tracks
            if credits[track_id].get(future_id) == "primary"
            and releases[release_id][2].startswith("2015-")
        ]
        return [
            track_result(track_id) for track_id in sorted(matching, key=track_sort_key)
        ]

    if task == 2:
        matching = [
            track_id
            for track_id in tracks
            if credits[track_id].get(future_id) == "primary"
            and credits[track_id].get(young_thug_id) == "featured"
        ]
        return [
            track_result(track_id) for track_id in sorted(matching, key=track_sort_key)
        ]

    if task == 3:
        matching = [
            track_id
            for track_id in tracks
            if credits[track_id].get(future_id) == "primary"
            and "featured" not in credits[track_id].values()
        ]
        return [
            track_result(track_id) for track_id in sorted(matching, key=track_sort_key)
        ]

    if task == 4:
        result = []
        for year in range(2014, 2025):
            matching = [
                track
                for track in dataset.tracks
                if credits[track[0]].get(future_id) == "primary"
                and releases[track[1]][2].startswith(f"{year}-")
            ]
            known_durations = [track[3] for track in matching if track[3] is not None]
            result.append(
                (
                    year,
                    len(matching),
                    sum(known_durations),
                    sum(track[3] is None for track in matching),
                )
            )
        return result

    if task == 5:
        stats = collections.defaultdict(lambda: [0, 0, 0])
        for track_id, track_credits in credits.items():
            future_role = track_credits.get(future_id)
            if future_role is None:
                continue
            for artist_id, artist_role in track_credits.items():
                if artist_id == future_id:
                    continue
                stats[artist_id][0] += 1
                if future_role == "primary" and artist_role == "featured":
                    stats[artist_id][1] += 1
                if future_role == "featured" and artist_role == "primary":
                    stats[artist_id][2] += 1
        result = [
            (artist_id, artists[artist_id][1], *counts)
            for artist_id, counts in stats.items()
        ]
        return sorted(result, key=lambda row: (-row[2], row[0]))

    if task == 6:

        def collaborators(artist_id: int) -> set:
            result = set()
            for track_credits in credits.values():
                if artist_id in track_credits:
                    result.update(track_credits)
            result.discard(artist_id)
            return result

        common = collaborators(future_id) & collaborators(young_thug_id)
        common -= {future_id, young_thug_id}
        return [(artist_id, artists[artist_id][1]) for artist_id in sorted(common)]

    if task == 7:
        super_slimey_id = next(
            release_id
            for release_id, title, _ in dataset.releases
            if title == "SUPER SLIMEY"
        )
        required_tracks = {
            track_id
            for track_id, release_id, _, _ in dataset.tracks
            if release_id == super_slimey_id
        }
        tracks_by_playlist = collections.defaultdict(set)
        for playlist_id, _, track_id in dataset.playlist_tracks:
            tracks_by_playlist[playlist_id].add(track_id)
        return [
            (playlist_id, title)
            for playlist_id, title in sorted(dataset.playlists)
            if required_tracks <= tracks_by_playlist[playlist_id]
        ]

    if task == 8:
        streams_by_track = collections.Counter()
        for track_id, day, country_code, streams in dataset.daily_streams:
            if country_code == "US" and day.startswith("2024-"):
                streams_by_track[track_id] += streams

        result = []
        target_ids = [
            artists_by_name[name] for name in ("Future", "Young Thug", "Metro Boomin")
        ]
        for artist_id in target_ids:
            candidates = [
                (track_id, total)
                for track_id, total in streams_by_track.items()
                if artist_id in credits[track_id]
            ]
            totals = sorted({total for _, total in candidates}, reverse=True)
            ranks = {total: index + 1 for index, total in enumerate(totals)}
            for track_id, total in candidates:
                rank = ranks[total]
                if rank <= 3:
                    result.append(
                        (
                            artist_id,
                            artists[artist_id][1],
                            rank,
                            track_id,
                            tracks[track_id][2],
                            total,
                        )
                    )
        return sorted(result, key=lambda row: (row[0], row[2], row[3]))

    raise ValueError(f"Unknown task: {task}")


def read_dialect(path: Path) -> Dialect:
    lines = path.read_text(encoding="utf-8").splitlines()
    first_nonempty = None
    for line_number, line in enumerate(lines, start=1):
        if not line.strip():
            continue
        first_nonempty = (line_number, line)
        break
    if first_nonempty is None:
        raise ValueError("empty file: SQL dialect marker not found")

    line_number, line = first_nonempty
    match = DIALECT_RE.fullmatch(line)
    if match is None:
        raise ValueError(
            f"line {line_number}: the first non-empty line must be "
            "`-- dialect: sqlite` or `-- dialect: postgres`"
        )
    marker_count = sum(
        DIALECT_RE.fullmatch(candidate) is not None for candidate in lines
    )
    if marker_count != 1:
        raise ValueError("SQL dialect marker must occur exactly once")
    return match.group(1).lower()


def read_queries(path: Path) -> Dict[int, str]:
    queries = {}
    current_task: Optional[int] = None
    current_lines: List[str] = []

    for line_number, line in enumerate(
        path.read_text(encoding="utf-8").splitlines(), start=1
    ):
        header = HEADER_RE.match(line)
        footer = FOOTER_RE.match(line)

        if header:
            task = int(header.group(1))
            if current_task is not None:
                raise ValueError(
                    f"line {line_number}: query {current_task} is not closed"
                )
            if task in queries:
                raise ValueError(f"line {line_number}: duplicate query {task}")
            current_task = task
            current_lines = []
            continue

        if footer:
            task = int(footer.group(1))
            if current_task != task:
                raise ValueError(
                    f"line {line_number}: unexpected end of query {task}"
                )
            query = "\n".join(current_lines).strip()
            if not query:
                raise ValueError(f"query {task} is empty")
            queries[task] = query
            current_task = None
            current_lines = []
            continue

        if current_task is not None:
            current_lines.append(line)

    if current_task is not None:
        raise ValueError(f"query {current_task} is not closed")

    missing = [task for task in TASKS if task not in queries]
    if missing:
        raise ValueError(
            "missing queries: " + ", ".join(str(task) for task in missing)
        )
    return queries


def split_sql_statements(sql: str) -> List[str]:
    statements = []
    current = []
    state = "normal"
    dollar_quote = ""
    index = 0

    while index < len(sql):
        char = sql[index]
        next_char = sql[index + 1] if index + 1 < len(sql) else ""

        if state == "normal":
            if char == "'":
                state = "single_quote"
                current.append(char)
            elif char == '"':
                state = "double_quote"
                current.append(char)
            elif char == "-" and next_char == "-":
                state = "line_comment"
                current.extend((char, next_char))
                index += 1
            elif char == "/" and next_char == "*":
                state = "block_comment"
                current.extend((char, next_char))
                index += 1
            elif char == "$":
                match = DOLLAR_QUOTE_RE.match(sql, index)
                if match is None:
                    current.append(char)
                else:
                    dollar_quote = match.group(0)
                    state = "dollar_quote"
                    current.append(dollar_quote)
                    index = match.end() - 1
            elif char == ";":
                if strip_sql_comments("".join(current)).strip():
                    statements.append("".join(current).strip())
                current = []
            else:
                current.append(char)
        elif state == "single_quote":
            current.append(char)
            if char == "'":
                if next_char == "'":
                    current.append(next_char)
                    index += 1
                else:
                    state = "normal"
        elif state == "double_quote":
            current.append(char)
            if char == '"':
                if next_char == '"':
                    current.append(next_char)
                    index += 1
                else:
                    state = "normal"
        elif state == "line_comment":
            current.append(char)
            if char == "\n":
                state = "normal"
        elif state == "block_comment":
            current.append(char)
            if char == "*" and next_char == "/":
                current.append(next_char)
                index += 1
                state = "normal"
        elif state == "dollar_quote":
            if sql.startswith(dollar_quote, index):
                current.append(dollar_quote)
                index += len(dollar_quote) - 1
                state = "normal"
                dollar_quote = ""
            else:
                current.append(char)
        index += 1

    if state in {"single_quote", "double_quote", "block_comment", "dollar_quote"}:
        raise ValueError("unterminated string, quoted identifier, or comment")

    if strip_sql_comments("".join(current)).strip():
        statements.append("".join(current).strip())
    return statements


def strip_sql_comments(sql: str, dialect: Optional[Dialect] = None) -> str:
    result = []
    state = "normal"
    dollar_quote = ""
    block_comment_depth = 0
    index = 0

    while index < len(sql):
        char = sql[index]
        next_char = sql[index + 1] if index + 1 < len(sql) else ""

        if state == "normal":
            if char == "'":
                state = "single_quote"
                result.append(char)
            elif char == '"':
                state = "double_quote"
                result.append(char)
            elif char == "-" and next_char == "-":
                state = "line_comment"
                result.extend((" ", " "))
                index += 1
            elif char == "/" and next_char == "*":
                state = "block_comment"
                block_comment_depth = 1
                result.extend((" ", " "))
                index += 1
            elif char == "$":
                match = DOLLAR_QUOTE_RE.match(sql, index)
                if match is None:
                    result.append(char)
                else:
                    dollar_quote = match.group(0)
                    state = "dollar_quote"
                    result.append(dollar_quote)
                    index = match.end() - 1
            else:
                result.append(char)
        elif state == "single_quote":
            result.append(char)
            if char == "'":
                if next_char == "'":
                    result.append(next_char)
                    index += 1
                else:
                    state = "normal"
        elif state == "double_quote":
            result.append(char)
            if char == '"':
                if next_char == '"':
                    result.append(next_char)
                    index += 1
                else:
                    state = "normal"
        elif state == "line_comment":
            result.append("\n" if char == "\n" else " ")
            if char == "\n":
                state = "normal"
        elif state == "block_comment":
            result.append("\n" if char == "\n" else " ")
            if dialect == "postgres" and char == "/" and next_char == "*":
                result.append(" ")
                index += 1
                block_comment_depth += 1
            elif char == "*" and next_char == "/":
                result.append(" ")
                index += 1
                block_comment_depth -= 1
                if block_comment_depth == 0:
                    state = "normal"
        elif state == "dollar_quote":
            if sql.startswith(dollar_quote, index):
                result.append(dollar_quote)
                index += len(dollar_quote) - 1
                state = "normal"
                dollar_quote = ""
            else:
                result.append(char)
        index += 1

    return "".join(result)


def strip_sql_literals(sql: str, dialect: Optional[Dialect] = None) -> str:
    result = []
    state = "normal"
    dollar_quote = ""
    postgres_escape_string = False
    index = 0

    while index < len(sql):
        char = sql[index]
        next_char = sql[index + 1] if index + 1 < len(sql) else ""

        if state == "normal":
            if char == "'":
                postgres_escape_string = (
                    dialect == "postgres"
                    and index > 0
                    and sql[index - 1] in {"e", "E"}
                    and (
                        index < 2
                        or not (
                            sql[index - 2].isalnum() or sql[index - 2] == "_"
                        )
                    )
                )
                state = "single_quote"
                result.append(" ")
            elif char == '"':
                state = "double_quote"
                result.append(" ")
            elif dialect == "sqlite" and char == "`":
                state = "backtick_quote"
                result.append(" ")
            elif dialect == "sqlite" and char == "[":
                state = "bracket_quote"
                result.append(" ")
            elif dialect == "postgres" and char == "$":
                match = DOLLAR_QUOTE_RE.match(sql, index)
                if match is None:
                    result.append(char)
                else:
                    dollar_quote = match.group(0)
                    state = "dollar_quote"
                    result.extend(" " * len(dollar_quote))
                    index = match.end() - 1
            else:
                result.append(char)
        elif state == "single_quote":
            result.append("\n" if char == "\n" else " ")
            if postgres_escape_string and char == "\\" and next_char:
                result.append("\n" if next_char == "\n" else " ")
                index += 1
            elif char == "'":
                if next_char == "'":
                    result.append(" ")
                    index += 1
                else:
                    state = "normal"
                    postgres_escape_string = False
        elif state in {"double_quote", "backtick_quote"}:
            result.append("\n" if char == "\n" else " ")
            quote = '"' if state == "double_quote" else "`"
            if char == quote:
                if next_char == quote:
                    result.append(" ")
                    index += 1
                else:
                    state = "normal"
        elif state == "bracket_quote":
            result.append("\n" if char == "\n" else " ")
            if char == "]":
                state = "normal"
        elif state == "dollar_quote":
            if sql.startswith(dollar_quote, index):
                result.extend(" " * len(dollar_quote))
                index += len(dollar_quote) - 1
                state = "normal"
                dollar_quote = ""
            else:
                result.append("\n" if char == "\n" else " ")
        index += 1

    return "".join(result)


def validate_query(
    query: str, task: Optional[int] = None, dialect: Optional[Dialect] = None
) -> str:
    statements = split_sql_statements(query)
    if len(statements) != 1:
        raise ValueError(f"expected one SQL statement, got {len(statements)}")

    statement = statements[0]
    uncommented = strip_sql_comments(statement)
    match = re.match(r"[A-Za-z_]+", uncommented.lstrip())
    keyword = match.group(0).upper() if match else ""
    if keyword not in {"SELECT", "WITH"}:
        raise ValueError("only a read-only SELECT or WITH ... SELECT query is allowed")
    sql_code = strip_sql_literals(strip_sql_comments(statement, dialect), dialect)
    required_features = list(REQUIRED_FEATURES.get(task, ()))
    if dialect is not None:
        required_features.extend(
            DIALECT_REQUIRED_FEATURES.get(dialect, {}).get(task, ())
        )
    for feature, pattern in required_features:
        if re.search(pattern, sql_code, re.IGNORECASE) is None:
            raise ValueError(f"task {task} requires {feature}")
    return statement


def format_value(value) -> str:
    if value is None or value == NULL_MARKER:
        return "NULL"
    return str(value).replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n")


def write_rows(path: Path, columns: Sequence[str], rows: Sequence[Tuple]) -> None:
    lines = ["\t".join(columns)]
    lines.extend("\t".join(format_value(value) for value in row) for row in rows)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def save_diagnostics(
    directory: Path,
    dialect: Dialect,
    dataset: Dataset,
    task: int,
    seed: int,
    query: str,
    expected_columns: Sequence[str],
    expected_rows: Sequence[Tuple],
    actual_columns: Sequence[str],
    actual_rows: Sequence[Tuple],
    message: str,
) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    if dialect == "sqlite":
        database_script = dataset_sql(dataset)
    else:
        database_script = f"""\
BEGIN;
DROP SCHEMA IF EXISTS sql_debug CASCADE;
CREATE SCHEMA sql_debug;
SET LOCAL search_path TO sql_debug, pg_catalog;
{dataset_sql(dataset)}
COMMIT;
"""
    (directory / "database.sql").write_text(database_script, encoding="utf-8")

    query_script = f"-- dialect: {dialect}\n"
    if dialect == "postgres":
        query_script += "SET search_path TO sql_debug, pg_catalog;\n"
    (directory / "query.sql").write_text(
        query_script + query + "\n", encoding="utf-8"
    )
    write_rows(directory / "expected.tsv", expected_columns, expected_rows)
    write_rows(directory / "actual.tsv", actual_columns, actual_rows)
    (directory / "README.txt").write_text(
        f"Task: {task}\n"
        f"Seed: {seed}\n"
        f"Dialect: {dialect}\n"
        f"Error: {message}\n\n"
        f"Run again:\n"
        f"python3 checker.py <queries.sql> {task} --seed {seed}\n",
        encoding="utf-8",
    )


def cleanup_diagnostics(directory: Path) -> None:
    if directory.exists():
        shutil.rmtree(directory)


def describe_difference(expected_rows, actual_rows) -> str:
    parts = [f"expected rows: {len(expected_rows)}, got: {len(actual_rows)}"]
    for index, (expected, actual) in enumerate(
        zip(expected_rows, actual_rows), start=1
    ):
        if expected != actual:
            parts.append(
                f"first difference at row {index}: "
                f"expected {expected!r}, got {actual!r}"
            )
            break
    else:
        if len(expected_rows) > len(actual_rows):
            parts.append("missing: " + repr(expected_rows[len(actual_rows) :][:5]))
        elif len(actual_rows) > len(expected_rows):
            parts.append("extra: " + repr(actual_rows[len(expected_rows) :][:5]))
    return "; ".join(parts)


def normalize_expected_rows(rows: Sequence[Tuple]) -> List[Tuple]:
    return [
        tuple(NULL_MARKER if value is None else str(value) for value in row)
        for row in rows
    ]


def run_checks(
    dialect: Dialect,
    queries: Dict[int, str],
    selected_task: Optional[int],
    seeds: Sequence[int],
    diagnostics_directory: Path,
    show_explain: bool,
) -> None:
    selected_tasks = (selected_task,) if selected_task is not None else TASKS

    for seed in seeds:
        dataset = generate_dataset(seed)
        sandbox = open_sandbox(dialect, dataset)

        try:
            for task in selected_tasks:
                query = queries[task]
                expected_rows = normalize_expected_rows(expected_answer(task, dataset))
                actual_columns: Tuple[str, ...] = ()
                actual_rows: List[Tuple] = []

                try:
                    statement = validate_query(query, task, dialect)
                    actual_columns, actual_rows = sandbox.execute(statement)

                    normalized_columns = tuple(
                        column.lower() for column in actual_columns
                    )
                    if normalized_columns != EXPECTED_COLUMNS[task]:
                        raise ValueError(
                            f"expected columns {EXPECTED_COLUMNS[task]}, "
                            f"got {actual_columns}"
                        )

                    if actual_rows != expected_rows:
                        raise ValueError(
                            describe_difference(expected_rows, actual_rows)
                        )
                except Exception as error:
                    message = str(error) or error.__class__.__name__
                    save_diagnostics(
                        diagnostics_directory,
                        dialect,
                        dataset,
                        task,
                        seed,
                        query,
                        EXPECTED_COLUMNS[task],
                        expected_rows,
                        actual_columns,
                        actual_rows,
                        message,
                    )
                    raise CheckFailure(task, seed, message) from error

            if show_explain:
                assert selected_task is not None
                try:
                    statement = validate_query(
                        queries[selected_task], selected_task, dialect
                    )
                    plan = sandbox.explain(statement)
                except Exception as error:
                    message = f"failed to build query plan: {error}"
                    raise ExplainFailure(selected_task, seed, message) from error
                print(
                    f"Plan for task {selected_task}, seed {seed} "
                    "(larger dataset):"
                )
                print(plan.rstrip())
        finally:
            sandbox.close()

    for task in selected_tasks:
        print(f"Task {task}: OK ({len(seeds)} seed(s))")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Check SQL queries")
    parser.add_argument("queries", type=Path, help="queries.sql file")
    parser.add_argument(
        "task",
        type=int,
        nargs="?",
        choices=TASKS,
        help="check only this task number",
    )
    parser.add_argument(
        "--seed",
        type=int,
        help="check only the dataset generated with this seed",
    )
    parser.add_argument(
        "--explain",
        action="store_true",
        help="show the query plan on a larger dataset after checking",
    )
    args = parser.parse_args()
    if args.explain and args.task is None:
        parser.error("--explain requires a task number")
    if args.explain and args.seed is None:
        parser.error("--explain requires a fixed --seed")
    return args


def main() -> int:
    args = parse_args()
    diagnostics_directory = args.queries.resolve().parent / ".sql_diagnostics"
    cleanup_diagnostics(diagnostics_directory)

    try:
        dialect = read_dialect(args.queries)
        queries = read_queries(args.queries)
    except (OSError, UnicodeError, ValueError) as error:
        print(f"Query file error: {error}", file=sys.stderr)
        return 2

    seeds = (args.seed,) if args.seed is not None else FIXED_SEEDS
    try:
        if dialect == "postgres":
            check_postgres()
        else:
            check_sqlite()
        run_checks(
            dialect,
            queries,
            args.task,
            seeds,
            diagnostics_directory,
            args.explain,
        )
    except PostgresUnavailable as error:
        print(f"PostgreSQL error: {error}", file=sys.stderr)
        return 2
    except SQLiteUnavailable as error:
        print(f"SQLite error: {error}", file=sys.stderr)
        return 2
    except CheckFailure as error:
        print(
            f"Task {error.task} failed, seed: {error.seed}\n{error}",
            file=sys.stderr,
        )
        print(f"Diagnostics: {diagnostics_directory}", file=sys.stderr)
        return 1
    except ExplainFailure as error:
        print(
            f"Task {error.task} passed, but the plan for seed "
            f"{error.seed} could not be built\n{error}",
            file=sys.stderr,
        )
        return 2

    cleanup_diagnostics(diagnostics_directory)
    print("All selected tasks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
