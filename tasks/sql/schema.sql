CREATE TABLE artist (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE
);

CREATE TABLE music_release (
    id INTEGER PRIMARY KEY,
    title TEXT NOT NULL,
    released_at DATE NOT NULL
);

CREATE TABLE track (
    id INTEGER PRIMARY KEY,
    release_id INTEGER NOT NULL REFERENCES music_release(id),
    title TEXT NOT NULL,
    duration_ms INTEGER CHECK (duration_ms IS NULL OR duration_ms > 0)
);

CREATE TABLE track_artist (
    track_id INTEGER NOT NULL REFERENCES track(id),
    artist_id INTEGER NOT NULL REFERENCES artist(id),
    role TEXT NOT NULL CHECK (role IN ('primary', 'featured')),
    PRIMARY KEY (track_id, artist_id)
);

CREATE TABLE daily_stream (
    track_id INTEGER NOT NULL REFERENCES track(id),
    day DATE NOT NULL,
    country_code TEXT NOT NULL CHECK (
        length(country_code) = 2
        AND substr(country_code, 1, 1) BETWEEN 'A' AND 'Z'
        AND substr(country_code, 2, 1) BETWEEN 'A' AND 'Z'
    ),
    streams BIGINT NOT NULL CHECK (streams >= 0),
    PRIMARY KEY (track_id, day, country_code)
);

CREATE TABLE playlist (
    id INTEGER PRIMARY KEY,
    title TEXT NOT NULL
);

CREATE TABLE playlist_track (
    playlist_id INTEGER NOT NULL REFERENCES playlist(id),
    position INTEGER NOT NULL CHECK (position > 0),
    track_id INTEGER NOT NULL REFERENCES track(id),
    PRIMARY KEY (playlist_id, position)
);

CREATE INDEX music_release_released_at_idx ON music_release (released_at);
CREATE INDEX track_release_id_idx ON track (release_id);
CREATE INDEX track_artist_artist_id_role_track_id_idx
    ON track_artist (artist_id, role, track_id);
CREATE INDEX daily_stream_country_day_track_idx
    ON daily_stream (country_code, day, track_id);
CREATE INDEX playlist_track_playlist_id_track_id_idx
    ON playlist_track (playlist_id, track_id);
CREATE INDEX playlist_track_track_id_playlist_id_idx
    ON playlist_track (track_id, playlist_id);
