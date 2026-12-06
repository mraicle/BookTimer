ALTER TABLE users ADD COLUMN staff_revoked_at TEXT
    CHECK (staff_revoked_at IS NULL OR (role IN ('provider','owner') AND active=0));

CREATE TABLE staff_invitations (
    id INTEGER PRIMARY KEY,
    email TEXT NOT NULL COLLATE NOCASE,
    role TEXT NOT NULL CHECK (role='provider'),
    secret_digest TEXT NOT NULL UNIQUE CHECK (length(secret_digest)=64),
    created_by INTEGER NOT NULL REFERENCES users(id),
    created_at INTEGER NOT NULL,
    expires_at INTEGER NOT NULL CHECK (expires_at>created_at),
    accepted_at INTEGER,
    accepted_user_id INTEGER UNIQUE REFERENCES users(id),
    revoked_at INTEGER,
    CHECK ((accepted_at IS NULL)=(accepted_user_id IS NULL)),
    CHECK (accepted_at IS NULL OR (accepted_at>=created_at AND accepted_at<expires_at AND revoked_at IS NULL))
) STRICT;
CREATE INDEX staff_invitations_email ON staff_invitations(email,expires_at);

CREATE TABLE staff_access_history (
    id INTEGER PRIMARY KEY,
    actor_id INTEGER NOT NULL REFERENCES users(id),
    account_id INTEGER REFERENCES users(id),
    invitation_id INTEGER REFERENCES staff_invitations(id),
    action TEXT NOT NULL CHECK (action IN ('INVITED','INVITATION_REVOKED','INVITATION_ACCEPTED','DISABLED','RESTORED','REVOKED')),
    reason TEXT,
    created_at TEXT NOT NULL,
    CHECK (account_id IS NOT NULL OR invitation_id IS NOT NULL)
) STRICT;

CREATE TABLE notification_preferences (
    user_id INTEGER PRIMARY KEY REFERENCES users(id),
    restock_alerts INTEGER NOT NULL DEFAULT 0 CHECK (restock_alerts IN (0,1)),
    inventory_alerts INTEGER NOT NULL DEFAULT 1 CHECK (inventory_alerts IN (0,1))
) STRICT;

ALTER TABLE notifications ADD COLUMN event_key TEXT;
CREATE UNIQUE INDEX notifications_event_once ON notifications(user_id,event_key) WHERE event_key IS NOT NULL;

CREATE TABLE missed_pickup_events (
    pickup_id INTEGER NOT NULL REFERENCES pickups(id),
    revision_id INTEGER NOT NULL CHECK (revision_id>=0),
    PRIMARY KEY (pickup_id,revision_id)
) STRICT;
