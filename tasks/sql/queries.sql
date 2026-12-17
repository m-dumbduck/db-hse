-- dialect: sqlite
-- Можно заменить sqlite на postgres.
-- Запишите каждый запрос между соответствующими маркерами.

-- query 1
SELECT track.id AS track_id, track.title AS track_title, music_release.title AS release_title, music_release.released_at
FROM track_artist
JOIN track ON track_artist.track_id = track.id
JOIN artist ON track_artist.artist_id = artist.id
JOIN music_release ON track.release_id = music_release.id
WHERE artist.name = 'Future' AND track_artist.role = 'primary' AND music_release.released_at >= '2015-01-01' AND music_release.released_at < '2016-01-01'
ORDER BY music_release.released_at, music_release.id, track.id
-- end query 1

-- query 2
SELECT track.id AS track_id, track.title AS track_title, music_release.title AS release_title, music_release.released_at
FROM track
JOIN music_release ON track.release_id = music_release.id
JOIN track_artist fut_ta ON fut_ta.track_id = track.id
JOIN artist fut ON fut_ta.artist_id = fut.id
JOIN track_artist young_ta ON young_ta.track_id = track.id
JOIN artist young ON young_ta.artist_id = young.id
WHERE fut.name = 'Future' AND young.name = 'Young Thug' AND young_ta.role == 'featured' AND fut_ta.role = 'primary'
ORDER BY music_release.released_at, music_release.id, track.id
-- end query 2

-- query 3
SELECT track.id AS track_id, track.title AS track_title, music_release.title AS release_title, music_release.released_at
FROM track_artist
JOIN track ON track_artist.track_id = track.id
JOIN artist ON track_artist.artist_id = artist.id
JOIN music_release ON track.release_id = music_release.id
WHERE artist.name = 'Future' AND track_artist.role = 'primary'
AND NOT EXISTS (
    SELECT 1
    FROM track_artist feat
    WHERE feat.track_id = track.id AND feat.role = 'featured'
)
ORDER BY music_release.released_at, music_release.id, track.id
-- end query 3

-- query 4
WITH RECURSIVE years(y) AS (
    VALUES (2014)
    UNION
    SELECT y + 1 FROM years WHERE y < 2024
),
stats AS (
    SELECT
        CAST(strftime('%Y', music_release.released_at) AS INTEGER) AS y,
        COUNT(*) AS track_count,
        SUM(track.duration_ms) FILTER (WHERE track.duration_ms IS NOT NULL) AS known_duration_ms,
        COUNT(*) FILTER (WHERE track.duration_ms IS NULL) AS unknown_duration_count
    FROM track_artist
    JOIN artist ON artist.id = track_artist.artist_id
    JOIN track ON track.id = track_artist.track_id
    JOIN music_release ON music_release.id = track.release_id
    WHERE artist.name = 'Future'
        AND track_artist.role = 'primary'
        AND music_release.released_at >= '2014-01-01'
        AND music_release.released_at < '2025-01-01'
    GROUP BY y
)

SELECT years.y AS year,
    COALESCE(stats.track_count, 0) AS track_count,
    COALESCE(stats.known_duration_ms, 0) AS known_duration_ms,
    COALESCE(stats.unknown_duration_count, 0) AS unknown_duration_count
FROM years
LEFT JOIN stats USING (y)
ORDER BY year;
-- end query 4

-- query 5
SELECT 
    other.id AS artist_id,
    other.name AS artist_name,
    COUNT(*) AS shared_track_count,
    COUNT(*) FILTER (
        WHERE fut_ta.role = 'primary' AND other_ta.role = 'featured'
    ) AS guest_on_future_count,
    COUNT(*) FILTER (
        WHERE fut_ta.role = 'featured' AND other_ta.role = 'primary'
    ) AS future_guest_count

FROM track_artist AS fut_ta 
JOIN track_artist AS other_ta ON fut_ta.track_id = other_ta.track_id
JOIN artist AS fut ON fut_ta.artist_id = fut.id
JOIN artist AS other ON other_ta.artist_id = other.id
WHERE fut.name = 'Future' AND other.id <> fut.id
GROUP BY other.id, other.name
ORDER BY shared_track_count DESC, artist_id ASC
-- end query 5

-- query 6
SELECT artist.id AS artist_id, artist.name AS artist_name
FROM artist
WHERE artist.name NOT IN ('Future', 'Young Thug') AND artist.id IN (
    SELECT track_artist.artist_id
    FROM track_artist
    JOIN track_artist fut_ta ON fut_ta.track_id = track_artist.track_id
    JOIN artist fut ON fut.id = fut_ta.artist_id
    WHERE fut.name = 'Future'

    INTERSECT

    SELECT track_artist.artist_id
    FROM track_artist
    JOIN track_artist young_ta ON young_ta.track_id = track_artist.track_id
    JOIN artist young ON young.id = young_ta.artist_id
    WHERE young.name = 'Young Thug'

)
ORDER BY artist.id
-- end query 6

-- query 7
SELECT 
    playlist.id AS playlist_id,
    playlist.title AS playlist_title

FROM playlist
WHERE NOT EXISTS (
    SELECT 1
    FROM track
    JOIN music_release ON music_release.id = track.release_id
    WHERE music_release.title = 'SUPER SLIMEY'
        AND NOT EXISTS (
            SELECT 1
            FROM playlist_track
            WHERE playlist_track.playlist_id = playlist.id
                AND playlist_track.track_id = track.id
        )
)
ORDER BY playlist.id
-- end query 7

-- query 8
SELECT *
FROM (
    SELECT 
        artist.id AS artist_id,
        artist.name AS artist_name, 
        DENSE_RANK() OVER (PARTITION BY artist.id ORDER BY SUM(daily_stream.streams) DESC) AS popularity_rank,
        track.id AS track_id,
        track.title AS track_title,
        SUM(daily_stream.streams) AS streams

    FROM track
    JOIN daily_stream ON daily_stream.track_id = track.id
    JOIN track_artist ON track_artist.track_id = track.id
    JOIN artist ON artist.id = track_artist.artist_id
    WHERE
        artist.name IN ('Future', 'Young Thug', 'Metro Boomin')
        AND daily_stream.day >= '2024-01-01' AND daily_stream.day < '2025-01-01'
        AND country_code = 'US'
    GROUP BY track.id, artist.id, artist.name, track.title
)
WHERE popularity_rank <= 3
ORDER BY artist_id, popularity_rank, track_id
-- end query 8
