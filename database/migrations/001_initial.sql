-- Phase 6A creates structure only. All application tables start empty.
CREATE TABLE users (
    id INTEGER PRIMARY KEY,
    role TEXT NOT NULL CHECK (role IN ('student', 'provider', 'owner')),
    student_id TEXT UNIQUE CHECK (student_id IS NULL OR (length(trim(student_id)) > 0 AND instr(student_id, '@') = 0)),
    email TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(email) > 0 AND email = trim(email)),
    full_name TEXT NOT NULL CHECK (length(trim(full_name)) > 0),
    course TEXT,
    year_level TEXT,
    section TEXT,
    password_hash TEXT NOT NULL CHECK (length(password_hash) > 0),
    active INTEGER NOT NULL CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    CHECK (role <> 'student' OR (student_id IS NOT NULL AND course IS NOT NULL AND year_level IS NOT NULL AND section IS NOT NULL))
) STRICT;

CREATE TABLE books (
    id INTEGER PRIMARY KEY,
    title TEXT NOT NULL CHECK (length(trim(title)) > 0),
    author TEXT NOT NULL CHECK (length(trim(author)) > 0),
    price_centavos INTEGER NOT NULL CHECK (price_centavos >= 0),
    stock_on_hand INTEGER NOT NULL CHECK (stock_on_hand >= 0),
    reserved_stock INTEGER NOT NULL DEFAULT 0 CHECK (reserved_stock BETWEEN 0 AND stock_on_hand),
    isbn TEXT,
    publisher TEXT,
    edition TEXT,
    subject TEXT,
    course TEXT,
    year_level TEXT,
    description TEXT,
    cover_path TEXT,
    restock_date TEXT,
    archived_at TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
) STRICT;

CREATE TABLE study_plans (
    id INTEGER PRIMARY KEY,
    student_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE RESTRICT,
    deadline_date TEXT NOT NULL,
    study_days INTEGER NOT NULL CHECK (study_days >= 0),
    confirmed_extension_days INTEGER NOT NULL DEFAULT 0 CHECK (confirmed_extension_days >= 0),
    extension_note TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    UNIQUE (student_id, book_id)
) STRICT;

CREATE TABLE orders (
    id INTEGER PRIMARY KEY,
    order_ref TEXT NOT NULL UNIQUE CHECK (length(trim(order_ref)) > 0),
    student_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    status TEXT NOT NULL CHECK (status IN ('PENDING', 'CONFIRMED', 'PREPARING', 'READY_FOR_PICKUP', 'COMPLETED', 'CANCELLED', 'REJECTED')),
    total_centavos INTEGER NOT NULL CHECK (total_centavos >= 0),
    payment_method TEXT NOT NULL CHECK (payment_method = 'PAY_ON_PICKUP'),
    payment_status TEXT NOT NULL CHECK (payment_status IN ('UNPAID', 'PAID', 'NOT_DUE')),
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    completed_at TEXT,
    paid_at TEXT,
    cancellation_or_rejection_reason TEXT,
    CHECK (
        (status = 'COMPLETED' AND payment_status = 'PAID' AND paid_at IS NOT NULL AND completed_at IS NOT NULL)
        OR (status IN ('CANCELLED', 'REJECTED') AND payment_status = 'NOT_DUE' AND paid_at IS NULL AND completed_at IS NULL)
        OR (status IN ('PENDING', 'CONFIRMED', 'PREPARING', 'READY_FOR_PICKUP') AND payment_status = 'UNPAID' AND paid_at IS NULL AND completed_at IS NULL)
    )
) STRICT;

CREATE TABLE order_items (
    id INTEGER PRIMARY KEY,
    order_id INTEGER NOT NULL REFERENCES orders(id) ON DELETE RESTRICT,
    book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE RESTRICT,
    title_snapshot TEXT NOT NULL,
    author_snapshot TEXT NOT NULL,
    unit_price_centavos INTEGER NOT NULL CHECK (unit_price_centavos >= 0),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    UNIQUE (order_id, book_id)
) STRICT;

CREATE TABLE order_history (
    id INTEGER PRIMARY KEY,
    order_id INTEGER NOT NULL REFERENCES orders(id) ON DELETE RESTRICT,
    actor_user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    event_type TEXT NOT NULL CHECK (event_type IN ('CREATED', 'STATUS_CHANGED', 'PICKUP_ASSIGNED', 'PICKUP_UPDATED')),
    from_status TEXT CHECK (from_status IN ('PENDING', 'CONFIRMED', 'PREPARING', 'READY_FOR_PICKUP', 'COMPLETED', 'CANCELLED', 'REJECTED')),
    to_status TEXT CHECK (to_status IN ('PENDING', 'CONFIRMED', 'PREPARING', 'READY_FOR_PICKUP', 'COMPLETED', 'CANCELLED', 'REJECTED')),
    reason TEXT,
    details_json TEXT,
    created_at TEXT NOT NULL
) STRICT;

CREATE TABLE pickups (
    id INTEGER PRIMARY KEY,
    order_id INTEGER NOT NULL UNIQUE REFERENCES orders(id) ON DELETE RESTRICT,
    scheduled_at TEXT NOT NULL,
    location TEXT NOT NULL CHECK (length(trim(location)) > 0),
    instructions TEXT,
    created_by INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    updated_by INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
) STRICT;

CREATE TABLE inventory_history (
    id INTEGER PRIMARY KEY,
    book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE RESTRICT,
    actor_user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    order_id INTEGER REFERENCES orders(id) ON DELETE RESTRICT,
    event_type TEXT NOT NULL CHECK (event_type IN ('ADD', 'ADJUST', 'RESERVE', 'RELEASE', 'FULFILL', 'ARCHIVE', 'RESTORE', 'RESTOCK_UPDATE', 'PRICE_UPDATE')),
    stock_delta INTEGER NOT NULL,
    reserved_delta INTEGER NOT NULL,
    reason TEXT,
    details_json TEXT,
    created_at TEXT NOT NULL
) STRICT;

CREATE TABLE notifications (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE RESTRICT,
    order_id INTEGER REFERENCES orders(id) ON DELETE RESTRICT,
    book_id INTEGER REFERENCES books(id) ON DELETE RESTRICT,
    type TEXT NOT NULL,
    title TEXT NOT NULL,
    message TEXT NOT NULL,
    created_at TEXT NOT NULL,
    read_at TEXT
) STRICT;

CREATE INDEX books_archive_title ON books(archived_at, title);
CREATE INDEX orders_student_date ON orders(student_id, created_at);
CREATE INDEX orders_status_date ON orders(status, created_at);
CREATE INDEX order_items_book ON order_items(book_id);
CREATE INDEX order_history_order_date ON order_history(order_id, created_at);
CREATE INDEX pickups_date ON pickups(scheduled_at);
CREATE INDEX inventory_history_book_date ON inventory_history(book_id, created_at);
CREATE INDEX notifications_user_read_date ON notifications(user_id, read_at, created_at);
