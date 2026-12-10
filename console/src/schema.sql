CREATE TABLE console_settings (
    id INTEGER PRIMARY KEY CHECK (id = 1),
    demo INTEGER NOT NULL CHECK (demo IN (0, 1))
) STRICT;

CREATE TABLE accounts (
    id INTEGER PRIMARY KEY,
    username TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(username) BETWEEN 3 AND 32),
    name TEXT NOT NULL CHECK (length(name) BETWEEN 1 AND 80),
    role TEXT NOT NULL CHECK (role IN ('student', 'provider')),
    password_hash TEXT NOT NULL CHECK (password_hash GLOB '$argon2id$*')
) STRICT;
CREATE UNIQUE INDEX one_provider ON accounts(role) WHERE role = 'provider';

CREATE TABLE books (
    id INTEGER PRIMARY KEY,
    title TEXT NOT NULL CHECK (length(title) BETWEEN 1 AND 90),
    author TEXT NOT NULL CHECK (length(author) BETWEEN 1 AND 72),
    subject TEXT NOT NULL DEFAULT '',
    price INTEGER NOT NULL CHECK (price BETWEEN 0 AND 9999999),
    stock INTEGER NOT NULL CHECK (stock BETWEEN 0 AND 999),
    restock TEXT CHECK (restock IS NULL OR length(restock) = 10),
    revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1)
) STRICT;

CREATE TABLE plans (
    student_id INTEGER NOT NULL REFERENCES accounts(id),
    book_id INTEGER NOT NULL REFERENCES books(id),
    deadline TEXT NOT NULL CHECK (length(deadline) = 10),
    study_days INTEGER NOT NULL CHECK (study_days BETWEEN 0 AND 365),
    extension_days INTEGER NOT NULL CHECK (extension_days BETWEEN 0 AND 365),
    revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1),
    removed INTEGER NOT NULL DEFAULT 0 CHECK (removed IN (0, 1)),
    PRIMARY KEY (student_id, book_id)
) STRICT;

CREATE TABLE orders (
    id INTEGER PRIMARY KEY,
    student_id INTEGER NOT NULL REFERENCES accounts(id),
    book_id INTEGER NOT NULL REFERENCES books(id),
    title TEXT NOT NULL,
    author TEXT NOT NULL,
    quantity INTEGER NOT NULL CHECK (quantity BETWEEN 1 AND 999),
    unit_price INTEGER NOT NULL CHECK (unit_price BETWEEN 0 AND 9999999),
    status INTEGER NOT NULL DEFAULT 0 CHECK (status BETWEEN 0 AND 5),
    note TEXT NOT NULL DEFAULT '',
    revision INTEGER NOT NULL DEFAULT 1 CHECK (revision >= 1),
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
CREATE INDEX orders_by_student ON orders(student_id, id DESC);
CREATE INDEX orders_by_book_and_status ON orders(book_id, status);

-- Status codes 1 and 2 are confirmed and ready. These are the only reservations.
CREATE VIEW inventory AS
SELECT books.*, COALESCE((SELECT sum(quantity) FROM orders
    WHERE book_id = books.id AND status IN (1, 2)), 0) AS reserved
FROM books;

CREATE TABLE pickups (
    order_id INTEGER PRIMARY KEY REFERENCES orders(id),
    date TEXT NOT NULL CHECK (length(date) = 10),
    time TEXT NOT NULL CHECK (length(time) = 5),
    location TEXT NOT NULL CHECK (length(location) BETWEEN 1 AND 80)
) STRICT;

CREATE TABLE payments (
    order_id INTEGER PRIMARY KEY REFERENCES orders(id),
    provider_id INTEGER NOT NULL REFERENCES accounts(id),
    amount INTEGER NOT NULL CHECK (amount >= 0),
    recorded_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;
