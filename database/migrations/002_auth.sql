ALTER TABLE users ADD COLUMN appearance TEXT NOT NULL DEFAULT 'light'
    CHECK (appearance IN ('light', 'dark', 'system'));

CREATE TABLE sessions (
    id INTEGER PRIMARY KEY,
    token_hash TEXT NOT NULL UNIQUE CHECK (length(token_hash) = 64),
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    created_at INTEGER NOT NULL,
    last_seen_at INTEGER NOT NULL CHECK (last_seen_at >= created_at),
    expires_at INTEGER NOT NULL CHECK (expires_at > created_at AND expires_at - created_at <= 86400),
    revoked_at INTEGER
) STRICT;

CREATE INDEX sessions_user ON sessions(user_id) WHERE revoked_at IS NULL;
CREATE INDEX sessions_expiry ON sessions(expires_at) WHERE revoked_at IS NULL;

CREATE TRIGGER revoke_sessions_on_access_change
AFTER UPDATE OF active, role ON users
WHEN (OLD.active = 1 AND NEW.active = 0) OR OLD.role <> NEW.role
BEGIN
    UPDATE sessions SET revoked_at = CAST(strftime('%s', 'now') AS INTEGER)
    WHERE user_id = NEW.id AND revoked_at IS NULL;
END;

CREATE TABLE security_audit (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    event_type TEXT NOT NULL CHECK (event_type IN ('INITIAL_OWNER_PROVISIONED', 'PASSWORD_CHANGED')),
    created_at TEXT NOT NULL
) STRICT;

CREATE UNIQUE INDEX one_initial_owner_event ON security_audit(event_type)
    WHERE event_type = 'INITIAL_OWNER_PROVISIONED';
