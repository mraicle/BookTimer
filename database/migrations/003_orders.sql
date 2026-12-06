CREATE TABLE order_submissions (
    student_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    idempotency_key TEXT NOT NULL CHECK (length(idempotency_key) BETWEEN 16 AND 128),
    accepted_items TEXT NOT NULL,
    order_id INTEGER NOT NULL UNIQUE REFERENCES orders(id) ON DELETE RESTRICT,
    PRIMARY KEY (student_id, idempotency_key)
) STRICT;

CREATE TABLE order_payments (
    order_id INTEGER PRIMARY KEY REFERENCES orders(id) ON DELETE RESTRICT,
    actor_user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    amount_centavos INTEGER NOT NULL CHECK (amount_centavos >= 0),
    paid_at TEXT NOT NULL
) STRICT;

CREATE TABLE pickup_revisions (
    history_id INTEGER PRIMARY KEY REFERENCES order_history(id) ON DELETE RESTRICT,
    scheduled_at TEXT NOT NULL,
    location TEXT NOT NULL,
    instructions TEXT,
    previous_scheduled_at TEXT,
    previous_location TEXT,
    previous_instructions TEXT
) STRICT;
