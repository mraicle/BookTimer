-- Retrying the same checkout must return its original order.
CREATE TABLE order_submissions (
    student_id INTEGER NOT NULL REFERENCES accounts(id),
    request_key TEXT NOT NULL CHECK (length(request_key) = 32),
    order_id INTEGER NOT NULL UNIQUE REFERENCES orders(id),
    PRIMARY KEY (student_id, request_key)
) STRICT;
