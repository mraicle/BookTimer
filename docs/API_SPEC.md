# BookTimer — API and routing contract v1.0

Planning contract; endpoints implemented incrementally. Same-origin Crow server serves local static assets and JSON `/api/*`; no permissive cross-origin access. Browser never opens SQLite directly. All endpoints enforce auth and role/ownership server-side. Use `application/json` for JSON requests/responses; reject wrong types and unexpected sensitive fields. All IDs server-assigned; timestamps and prices authoritative on server. Public production serving requires HTTPS; local dev loopback only. Session cookie HttpOnly, SameSite=Lax or Strict as appropriate, Secure in HTTPS environments; secure random session token, hash at rest, expiry and revocation. CSRF token for mutating cookie-authenticated requests and validate origin; generic auth errors, rate-limit login/register. Library-backed password hashing, no credentials in URLs/logs. Use textContent or safe escaping for user content.

## Conventions
Success: `{ "data": ... }` (or 204 for no body); list `{ "data": [...], "pagination": { "page": 1, "pageSize": 20, "total": 0 } }`. Error `{ "error": { "code": "OUT_OF_STOCK", "message": "Not enough available copies.", "fields": {} } }`. HTTP 200 read/update, 201 create, 400 malformed request, 401 unauthenticated, 403 forbidden role, 404 absent or inaccessible resource, 409 conflict (stock/price/status/duplicate), 422 valid JSON but invalid fields, 429 throttled, 500 generic server error. Avoid leaking whether another user's order exists. Default pagination 20, max 100; whitelist sort/filter. Date-only ISO, timestamp UTC ISO, monetary integers centavos, status enums as in schema. Never return password hash, token hash, internal paths or SQL errors. Expose CSRF token only to appropriate same-origin session; design exact mechanism before auth implementation.

## Routes

Phase 6A serves a local development landing page at `/` and the diagnostics below. Auth and portal routes describe later integration. Diagnostics are local and public by design. Unknown application routes return a JSON `404`. Crow handles HTTP messages that fail protocol parsing before route dispatch.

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
| POST /api/auth/change-password | Signed in | currentPassword, newPassword; revoke other sessions; rate limit |
| GET /api/books | Signed in | student active listings; provider include archived via filter; q, availability, course, page |
| GET /api/books/{id} | Signed in | book info; archived visible provider or related student plan/history only |
| POST /api/provider/books | Management | title, author, priceCentavos, stockOnHand, optional metadata/restockDate |
| PATCH /api/provider/books/{id} | Management | editable catalog metadata and price; not reservedStock |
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

## Example payloads (illustration only)
`POST /api/orders/quote`: `{ "items": [{ "bookId": 12, "quantity": 2 }] }`
Response: `{ "data": { "items": [{ "bookId": 12, "title": "Example book", "unitPriceCentavos": 35000, "quantity": 2, "lineTotalCentavos": 70000, "available": 4 }], "totalCentavos": 70000, "paymentMethod": "PAY_ON_PICKUP" } }`

`POST /api/orders`: `{ "items": [{ "bookId": 12, "quantity": 2, "expectedUnitPriceCentavos": 35000 }], "idempotencyKey": "<client-generated-unique-key>" }`
Response 201: `{ "data": { "id": 42, "orderRef": "BT-000042", "status": "PENDING", "totalCentavos": 70000, "paymentStatus": "UNPAID" } }`. Retried identical request with same key returns existing order; changed payload with same key conflicts. Actual display reference format may vary, must be unique.

`POST /api/provider/orders/42/transition`: `{ "expectedStatus": "PENDING", "targetStatus": "CONFIRMED" }`. If no stock: 409 OUT_OF_STOCK and no partial reservation. Pickup assignment then READY_FOR_PICKUP permitted with schedule. Completion records paid/collected; server handles stock. Terminal states immutable.

Plan recommendation response fields: bookId, originalDeadline, confirmedExtensionDays, effectiveDeadline, studyDays, latestBuy, slackDays, availableStock, restockDate nullable, action (BUY_NOW/BUY_BY/WAIT_FOR_RESTOCK/USE_ALTERNATIVE), reason, overdue boolean, archived boolean. Dates as ISO. Backend computes using Manila calendar date; don't accept client-supplied today in live API. Unit tests may inject date. Student frontend refreshes on focus, after writes, and modest interval only while visible; provider likewise. No need for websocket in MVP.
