# BookTimer — database specification v1.0

The Phase 6A migration is `database/migrations/001_initial.sql`. It creates empty tables for users, books, study plans, orders and line items, order and inventory history, pickups, and notifications. SQLite `STRICT` tables enforce the approved types and relational constraints. The server applies migrations in order and records the application ID and schema version in SQLite. Each connection enables foreign keys and a bounded busy timeout. The persistent database lives in an ignored local data directory outside the public assets.

Phase 6B adds `database/migrations/002_auth.sql`, which adds account appearance, sessions, and a security audit. Existing rows are preserved and receive the `light` appearance default. Staff invitation and activation records, the order idempotency contract, and configurable business bounds remain deferred. Use isolated fixtures for tests and demos.

## Tables
All IDs INTEGER PRIMARY KEY unless specified. Text timestamps are server-generated UTC ISO 8601; date-only fields YYYY-MM-DD in Asia/Manila; convert pickup local date/time to UTC for storage and render in Asia/Manila. Required columns NOT NULL except explicitly optional. Monetary fields integer centavos, quantities integers, CHECK bounds. Foreign keys default RESTRICT; no cascade deletion of order/audit data. Normalize IDs/emails consistently, unique indexed values, no secrets in logs.

| Table | Fields and constraints |
|---|---|
| users | id, role CHECK(student/provider/owner), student_id nullable unique (required for students), email unique normalized, full_name, course/year_level/section nullable for Providers and Owners and required for Students, password_hash, active boolean, created_at, updated_at. Use normalized email for login. Student ID remains a student profile identifier and cannot contain `@`. |
| sessions | id, token_hash unique, user_id FK, created_at, last_seen_at, expires_at, revoked_at nullable. Session timestamps use integer Unix seconds in UTC for exact comparisons. Indexes cover outstanding sessions by account and expiry. CSRF values are derived using the bearer token and are separate from the stored digest. |
| security_audit | id, user_id FK, event_type, created_at UTC. Records initial Owner provisioning and password change without email addresses, passwords, hashes, or bearer tokens. An index enforces a single initial Owner event. |
| books | id, title, author, price_centavos >=0, stock_on_hand >=0, reserved_stock >=0 and <= stock_on_hand, isbn/publisher/edition/subject/course/year_level/description/cover_path/restock_date nullable, archived_at nullable, created_at, updated_at. Optional unique ISBN only if appropriate editions and data validated. |
| study_plans | id, student_id FK users, book_id FK, deadline_date, study_days >=0, confirmed_extension_days >=0 default 0, extension_note nullable, created_at, updated_at; UNIQUE(student_id, book_id) for MVP. Do not store computed slack as truth. |
| orders | id, order_ref unique opaque display identifier, student_id FK, status CHECK(PENDING/CONFIRMED/PREPARING/READY_FOR_PICKUP/COMPLETED/CANCELLED/REJECTED), total_centavos >=0, payment_method CHECK(PAY_ON_PICKUP), payment_status CHECK(UNPAID/PAID/NOT_DUE), created_at, updated_at, completed_at nullable, cancellation_or_rejection_reason nullable. paid_at nullable; optional idempotency key unique per student to prevent duplicate order creation. |
| order_items | id, order_id FK, book_id FK, title_snapshot, author_snapshot, unit_price_centavos >=0, quantity >0; UNIQUE(order_id,book_id). Line total derived from quantity * unit price with checked arithmetic. |
| order_history | id, order_id FK, actor_user_id FK, event_type (CREATED/STATUS_CHANGED/PICKUP_ASSIGNED/PICKUP_UPDATED), from_status nullable, to_status nullable, reason nullable, details_json nullable (validated, minimal pickup old/new data), created_at. Append-only. |
| pickups | id, order_id FK UNIQUE, scheduled_at UTC, location, instructions nullable, created_by FK, updated_by FK, created_at, updated_at. Existing schedule retained on cancellation for history but shown as inactive. |
| inventory_history | id, book_id FK, actor_user_id FK, order_id nullable FK, event_type (ADD/ADJUST/RESERVE/RELEASE/FULFILL/ARCHIVE/RESTORE/RESTOCK_UPDATE/PRICE_UPDATE), stock_delta, reserved_delta, reason nullable, details_json nullable, created_at. |
| notifications | id, user_id FK, order_id nullable FK, book_id nullable FK, type, title, message, created_at, read_at nullable. No sensitive information for other users. |

Optional later: `restock_subscriptions` unique(user_id,book_id), `announcements` (provider authored, text only), settings for low-stock threshold/pickup defaults. If deferred, document and hide unfinished UI. Appearance may remain browser-local.

## Planned staff access records

Design staff authorization, invitation and activation records and an append-only access audit in Phase 6F. Remember who authorized, activated, revoked or disabled access and when. Separate email authorization from account activation. Activation must use verified, expiring, single-use invitations. Authorizing an email alone cannot create an active session. The Phase 6B database trigger revokes existing sessions when an account is disabled or its role changes. Phase 6F must also authorize every change server-side and reject any change that would leave zero active Owners in the same transaction as the access change.

## Relationships
- One user -> many orders, sessions, plans, notifications.
- One order -> one or more items, many history events, zero/one current pickup.
- One book -> many order items, study plans, inventory events.
- Book references survive archive; order item snapshots remain historical even after price/title updates. Do not hard-delete referenced books/users.

## Transactions and invariants
All mutating commands authorize the actor, validate inputs, use server timestamps. Use `BEGIN IMMEDIATE` for operations involving multiple rows or read-modify-write inventory; rollback on any failure. Do not hold transactions open across user interaction. Use conditional updates to check expected status/current availability; verify affected rows. Pending submission snapshots server prices and creates items/history/notification atomically, without reservations; if quote changed require explicit re-review. At confirmation check active books and all quantities, increase reserved_stock only; cancellation from reserved statuses decreases reserved_stock only; completion decreases both stock_on_hand and reserved_stock; cancellation from pending does neither. In every case stock_on_hand >= reserved_stock >=0. No duplicate transition side effects even on retry; reject invalid transitions with conflict. Provider stock edits cannot reduce below reserved count. Inventory events, order status, pickup and relevant notifications are written in same transaction as corresponding state changes. Reconcile sum of active reserved order quantities with reserved_stock in tests.

Payment invariant: UNPAID for nonterminal active orders; PAID for completed (including zero total, no money collected); NOT_DUE for cancelled/rejected. Snapshot totals remain immutable and amount due is derived (total only for active unpaid orders). Status history append-only; no direct client writes to database. Store price/quantity limits with checked 64-bit arithmetic to prevent overflow; e.g. max 10^8 centavos per item, quantity 1–100 per line, max 50 lines per order; these are proposed operational bounds, adjustable by owner.

## Indexes and reporting
Index orders(student_id,created_at), orders(status,created_at), order_items(book_id), order_history(order_id,created_at), pickups(scheduled_at), books(archived_at,title), study_plans(student_id), notifications(user_id,read_at,created_at), inventory_history(book_id,created_at). Use actual SQL query plans before adding complexity. Provider revenue = sum completed order totals in chosen local date range; cancellations/rejections counted separately. Student queries always constrain owner. Use SQLite backup mechanism for a live database; do not blindly copy a live WAL file. Test restart persistence and isolated migrations, concurrent last-copy confirmation, repeated requests, invalid quantity, price snapshots, role/ownership, and rollback.
