-- Run once in the shared database, as a schema owner.
-- The counter row serializes writers within one cluster through COMMIT.
CREATE TABLE IF NOT EXISTS asa_chat_sequence (
    cluster VARCHAR(48) CHARACTER SET ascii COLLATE ascii_bin NOT NULL PRIMARY KEY,
    last_id BIGINT UNSIGNED NOT NULL
) ENGINE=InnoDB;

CREATE TABLE IF NOT EXISTS asa_global_chat (
    cluster VARCHAR(48) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    id BIGINT UNSIGNED NOT NULL,
    event_id BINARY(16) NOT NULL,
    server_name VARCHAR(80) NOT NULL,
    player_name VARCHAR(128) NOT NULL,
    tribe_name VARCHAR(128) NOT NULL,
    message VARCHAR(1024) NOT NULL,
    is_admin BOOLEAN NOT NULL,
    created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (cluster, id),
    UNIQUE KEY event_key (event_id),
    KEY expiry (created_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
