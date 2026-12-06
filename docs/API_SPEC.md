# BookTimer — API and routing contract v1.0

Planning contract; endpoints implemented incrementally. Same-origin Crow server serves local static assets and JSON `/api/*`; no permissive cross-origin access. Browser never opens SQLite directly. All endpoints enforce auth and role/ownership server-side. Use `application/json` for JSON requests/responses; reject wrong types and unexpected sensitive fields. All IDs server-assigned; timestamps and prices authoritative on server. Public production serving requires HTTPS; local dev loopback only. Session cookie HttpOnly, SameSite=Lax or Strict as appropriate, Secure in HTTPS environments; secure random session token, hash at rest, expiry and revocation. CSRF token for mutating cookie-authenticated requests and validate origin; generic auth errors, rate-limit login/register. Library-backed password hashing, no credentials in URLs/logs. Use textContent or safe escaping for user content.

## Conventions
Success: `{ "data": ... }` (or 204 for no body); list `{ "data": [...], "pagination": { "page": 1, "pageSize": 20, "total": 0 } }`. Error `{ "error": { "code": "OUT_OF_STOCK", "message": "Not enough available copies.", "fields": {} } }`. HTTP 200 read/update, 201 create, 400 malformed request, 401 unauthenticated, 403 forbidden role, 404 absent or inaccessible resource, 409 conflict (stock/price/status/duplicate), 422 valid JSON but invalid fields, 429 throttled, 500 generic server error. Avoid leaking whether another user's order exists. Default pagination 20, max 100; whitelist sort/filter. Date-only ISO, timestamp UTC ISO, monetary integers centavos, status enums as in schema. Never return password hash, token hash, internal paths or SQL errors. Expose CSRF token only to appropriate same-origin session; design exact mechanism before auth implementation.

## Routes

The local server serves a development landing page at `/`, diagnostics, the Phase 6B account API and protected access checks, and the Phase 6C catalog API. Browser sign-in and full portal integration follow in Phase 7. Diagnostics are local and public by design. Unknown application routes return a JSON `404`. Crow handles HTTP messages that fail protocol parsing before route dispatch.

Management access below means an active Provider or Owner. Capitalized Owner refers to the staff role. Resource ownership means the signed-in user owns the specified record.
| Method/path | Access | Behavior |
|---|---|---|
| GET /, /login, /register | Public | Auth UI / route signed-in users to correct portal |
| GET /student/* | Student | Student views, server auth guard |
| GET /provider/* | Management | Shared management views, server auth guard |
| GET /api/health | Public local | Minimal health only, no sensitive environment |
| GET /api/ready | Public local | Read-only verification of the persistent BookTimer schema. Returns readiness data or `503 DATABASE_UNAVAILABLE`. |
| POST /api/auth/register | Public | studentId, fullName, course, yearLevel, section, email, password; forces the Student role and rejects client-supplied role or permissions |
| POST /api/auth/login | Public | email, password; verifies credentials and active status, sets session cookie, and returns safe role/profile and a server-selected destination. Students go to the student portal, Providers and Owners to the shared management portal. |
| GET /api/auth/me | Signed in | safe profile and role |
| POST /api/auth/logout | Signed in | revoke session and clear cookie |
| PATCH /api/profile | Signed in | allowed self fields; no role mutation; sensitive identifier/email changes separate verified flow or deferred |
| POST /api/auth/change-password | Signed in | currentPassword, newPassword; revoke all sessions including the caller; require fresh sign-in; rate limit |
| GET, PATCH /api/profile/appearance | Signed in | Get or set `appearance` to `light`, `dark`, or `system`. |
| GET /api/books | Signed in | active listings by default; management can include archived books; see the catalog API filters below |
| GET /api/books/{id} | Signed in | book details; management and students with their own matching plan or order can see archived detail |
| POST /api/provider/books | Management | title, author, priceCentavos, stockOnHand, optional metadata/restockDate |
| PATCH /api/provider/books/{id} | Management | partial update of catalog metadata or price |
| POST /api/provider/books/{id}/stock | Management | new physical count, reason; checks reservations |
| PATCH /api/provider/books/{id}/restock | Management | restockDate (nullable) |
| POST /api/provider/books/{id}/archive | Management | archive (reason); preserves history |
| POST /api/provider/books/{id}/restore | Management | restore listing |
| GET /api/study-plans | Student | own plans + computed C++ recommendations |
| POST /api/study-plans | Student | bookId, deadlineDate, studyDays, confirmedExtensionDays, extensionNote |
| PATCH /api/study-plans/{id} | Resource owner | same editable fields (bookId immutable) |
| DELETE /api/study-plans/{id} | Resource owner | remove personal plan only, never order |
| POST /api/orders/quote | Student | items [{bookId,quantity}]; returns current totals and availability, not reservation |
| POST /api/orders | Student | items with expectedUnitPriceCentavos, idempotencyKey; server recomputes; price mismatch 409 with current quote, require confirmation; pending order |
| GET /api/orders | Student | own orders, status/date filters and pagination |
| GET /api/orders/{id} | Student who placed the order / Management | full details, item snapshots, payment, timeline, pickup |
| POST /api/orders/{id}/cancel | Student who placed the order | pending or confirmed only; optional reason |
| GET /api/provider/orders | Management | all orders; q (ref/student/title), status, dates, page |
| POST /api/provider/orders/{id}/transition | Management | targetStatus, expectedStatus, reason if cancel/reject; enforce state machine |
| PUT /api/provider/orders/{id}/pickup | Management | scheduledAt (ISO UTC), location, instructions; allowed active statuses only |
| GET /api/provider/pickups | Management | scheduled date range/status |
| GET /api/provider/students | Management | operational lookup, minimal data, paginated |
| GET /api/provider/dashboard | Management | counts, recent orders, low-stock list |
| GET /api/provider/reports | Management | date range, demand, collected revenue and status counts |
| GET /api/student/dashboard | Student | own plan recommendations, counts and recent orders |
| GET /api/notifications | Signed in | own notifications and unread count |
| POST /api/notifications/{id}/read | Resource owner | mark read |

Planned Owner-only Staff & Access Management includes authorizing staff emails, issuing activation invitations, listing personnel, revoking access, disabling staff accounts, and auditing changes. Define the exact endpoints and invitation delivery in the backend phase. The server must verify individual permissions, reject removal of the last active Owner, and require secure activation and password authentication even for authorized emails.

Optional later: actual cover upload, restock subscriptions, announcements, account recovery. Document contracts before implementation; no nonfunctional controls in real mode. `/api/database` remains isolated Phase 0 smoke test only, not public production API.

## Phase 6B account API

- Use `http://127.0.0.1:8080` or the configured loopback port. Every account API and access-check request requires the configured `Host`. Every write requires the exact matching `Origin`. JSON writes also require `Content-Type: application/json`. Cross-origin API access is unsupported.
- Valid registration returns `201 {"data":{"account":{...}}}`. It creates an active Student account and does not start a session. Duplicate email or student ID returns generic `409 ACCOUNT_CONFLICT`. Registration rejects role, identity-verification, and permission fields. Email and school affiliation remain unverified.
- Login returns `200 {"data":{"account":{...},"destination":"/student/","csrfToken":"..."}}` and sets the HttpOnly session cookie. Provider and Owner destinations are `/provider/`. Unknown, disabled, and incorrect credentials share `401 INVALID_CREDENTIALS`. `GET /api/auth/me` returns the same data shape for a valid session without rotating its cookie. `csrfToken` is request protection and must be kept in page memory. The session bearer token is delivered only by cookie.
- The account fields are `id`, `role`, `fullName`, `email`, and `appearance`. Student responses also include `studentId`, `course`, `yearLevel`, and `section`. `PATCH /api/profile` returns `data.account`. Students can change name, course, year, and section. Providers and Owners can change their display name. Email, student ID, role, and account status are read-only.
- Cookie-authenticated writes require the session's `X-CSRF-Token` header. `GET` and `PATCH /api/profile/appearance` return `data.appearance`. Logout accepts an empty body. Logout and password change return `204` and clear the cookie. Password change requires the current password and revokes every session for that account.
- `GET /student/`, `/provider/`, and `/provider/staff/` return `data.access` for Student, management, and Owner access respectively. They verify the role and active account on the server. The staff access check performs no staff operation. Unauthenticated requests return `401`; disallowed roles or failed origin/CSRF checks return `403`.
- For JSON endpoints, malformed input returns `400`, oversized bodies `413`, unsupported content types `415`, invalid fields `422`, and throttling `429` with `Retry-After`. Text limits are 120 characters for name and course, 64 for student ID and section, and 32 for year level. Trim outer ASCII spaces from profile strings. Use email addresses with ASCII local parts and DNS-style domain labels, trim surrounding ASCII spaces, and lowercase ASCII letters. Quoted local parts and internationalized email local parts are deferred. Preserve student ID case and reject `@`, with no institution-specific format or domain requirement.
- Password policy uses 15–256 Unicode scalar values and at most 1,024 UTF-8 bytes. Spaces are allowed, control characters are rejected, and passwords are neither normalized nor truncated.

## Phase 6C catalog API

All catalog requests require a valid session and the configured loopback `Host`. For management writes, send the matching `Origin` and the session's `X-CSRF-Token`. Send `application/json` for JSON bodies, up to 8,192 bytes. The same two GET routes serve Students and management. Responses set `Cache-Control: no-store`.

| List query | Values and behavior |
|---|---|
| `q` | Literal substring of title, author, or subject, up to 150 characters |
| `course`, `subject`, `yearLevel` | Exact matches, each up to 120 characters. Leave empty to omit a filter. |
| `availability` | `all` (default), `in-stock` (one or more available), `low-stock` (one through five available), or `out-of-stock` (zero available). Specific stock filters apply to active books. |
| `archived` | `active` (default), `archived`, or `all`. `archived` and `all` require management. |
| `sort` | `title` (default, ascending), `newest` (creation date descending), `price-asc`, or `price-desc`. Ties use ID ascending, or ID descending for `newest`. |
| `page`, `pageSize` | Positive integers. `page` defaults to 1. `pageSize` defaults to 20 and is capped at 100. `total` counts matching rows before pagination. Empty results and pages beyond the last page return `data: []`. |

Search and exact text filters compare ASCII letters case-insensitively using SQLite. Percent and underscore are literal search characters. Encode query values in the URL and supply each key at most once.

- Book objects include `id`, `title`, `author`, `priceCentavos`, `isbn`, `publisher`, `edition`, `subject`, `course`, `yearLevel`, `description`, `coverUrl`, `restockDate`, `available`, `stockStatus`, `archived`, `createdAt`, and `updatedAt`. `stockStatus` is `in-stock`, `low-stock`, `out-of-stock`, or `archived`. Management also receives `stockOnHand`, `reservedStock`, and `archivedAt`. Empty optional fields are `null`. The `*At` fields are UTC timestamps.
- The server computes `available = stockOnHand - reservedStock`. Archived titles have `stockStatus: "archived"` even if the count is positive. Student lists contain active titles including titles with zero available stock. A Student opening an archived book linked to someone else's plan or order receives the same `404` as for a missing book. The API exposes catalog fields without inventory audit rows or storage paths.
- Create requires `title`, `author`, `priceCentavos`, and `stockOnHand`. It accepts optional `isbn`, `publisher`, `edition`, `subject`, `course`, `yearLevel`, `description`, and `restockDate`. The response is `201` with `data` holding the saved book and `Location: /api/books/{id}`. Every new book starts with zero reservations.
- The book PATCH route accepts one or more of the editable metadata fields and `priceCentavos`. Omitted fields retain their value. Clear optional text with `null` or an empty string. Adjust physical stock via `/stock` with `stockOnHand` and a nonblank `reason`. Pass `restockDate` to `/restock`; use `null` to clear it. Archive via `/archive` with a nonblank `reason`. Restore accepts an empty body or `{}`. All five updates return `200` with the current saved book in `data`.
- `priceCentavos` is a JSON integer in centavos of one Philippine peso, from 0 through 100,000,000 inclusive. For example, PHP 350.01 is `35001`. `stockOnHand` is a JSON integer from 0 through 1,000,000 inclusive. Numeric strings, fractions and exponent notation are rejected. Reserved and calculated fields are server-controlled.
- Title is at most 150 characters, author and individual optional metadata fields at most 120, and description and reasons at most 400. The server trims surrounding spaces, validates UTF-8 and permits line breaks in descriptions and reasons. ISBN, program and year level are free text. Confirm institutional formats and any ISBN uniqueness rules separately.
- A `restockDate` represents a valid `YYYY-MM-DD` civil date in Asia/Manila. Past estimates are allowed so staff can review or clear them. Setting a date records an estimate and leaves physical and reserved counts intact.
- Invalid fields, unsupported request fields or list parameters, and malformed numeric book IDs return `422 VALIDATION_ERROR`. Bad JSON or duplicate JSON keys return `400 BAD_REQUEST`. An unauthenticated or disabled account receives `401 AUTH_REQUIRED`. A role denial, failed origin check or failed CSRF check returns `403`. Reducing stock below reservations returns `409 STOCK_BELOW_RESERVED`. Oversized JSON returns `413` and an unsupported content type returns `415`.

The cover API is deferred. `coverUrl` is `null` and the approved frontend placeholder is the fallback. The catalog accepts metadata only, including for records that already have a stored `cover_path`.

## Example payloads (illustration only)
`POST /api/orders/quote`: `{ "items": [{ "bookId": 12, "quantity": 2 }] }`
Response: `{ "data": { "items": [{ "bookId": 12, "title": "Example book", "unitPriceCentavos": 35000, "quantity": 2, "lineTotalCentavos": 70000, "available": 4 }], "totalCentavos": 70000, "paymentMethod": "PAY_ON_PICKUP" } }`

`POST /api/orders`: `{ "items": [{ "bookId": 12, "quantity": 2, "expectedUnitPriceCentavos": 35000 }], "idempotencyKey": "<client-generated-unique-key>" }`
Response 201: `{ "data": { "id": 42, "orderRef": "BT-000042", "status": "PENDING", "totalCentavos": 70000, "paymentStatus": "UNPAID" } }`. Retried identical request with same key returns existing order; changed payload with same key conflicts. Actual display reference format may vary, must be unique.

`POST /api/provider/orders/42/transition`: `{ "expectedStatus": "PENDING", "targetStatus": "CONFIRMED" }`. If no stock: 409 OUT_OF_STOCK and no partial reservation. Pickup assignment then READY_FOR_PICKUP permitted with schedule. Completion records paid/collected; server handles stock. Terminal states immutable.

Plan recommendation response fields: bookId, originalDeadline, confirmedExtensionDays, effectiveDeadline, studyDays, latestBuy, slackDays, availableStock, restockDate nullable, action (BUY_NOW/BUY_BY/WAIT_FOR_RESTOCK/USE_ALTERNATIVE), reason, overdue boolean, archived boolean. Dates as ISO. Backend computes using Manila calendar date; don't accept client-supplied today in live API. Unit tests may inject date. Student frontend refreshes on focus, after writes, and modest interval only while visible; provider likewise. No need for websocket in MVP.
