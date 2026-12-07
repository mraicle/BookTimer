# BookTimer — API and routing contract v1.0

Planning contract; endpoints implemented incrementally. Same-origin Crow server serves local static assets and JSON `/api/*`; no permissive cross-origin access. Browser never opens SQLite directly. All endpoints enforce auth and role/ownership server-side. Use `application/json` for JSON requests/responses; reject wrong types and unexpected sensitive fields. All IDs server-assigned; timestamps and prices authoritative on server. Public production serving requires HTTPS; local dev loopback only. Session cookie HttpOnly, SameSite=Lax or Strict as appropriate, Secure in HTTPS environments; secure random session token, hash at rest, expiry and revocation. CSRF token for mutating cookie-authenticated requests and validate origin; generic auth errors, rate-limit login/register. Library-backed password hashing, no credentials in URLs/logs. Use textContent or safe escaping for user content.

## Conventions
Success: `{ "data": ... }` (or 204 for no body); list `{ "data": [...], "pagination": { "page": 1, "pageSize": 20, "total": 0 } }`. Error `{ "error": { "code": "OUT_OF_STOCK", "message": "Not enough available copies.", "fields": {} } }`. HTTP 200 read/update, 201 create, 400 malformed request, 401 unauthenticated, 403 forbidden role, 404 absent or inaccessible resource, 409 conflict (stock/price/status/duplicate), 422 valid JSON but invalid fields, 429 throttled, 500 generic server error. Avoid leaking whether another user's order exists. Default pagination 20, max 100; whitelist sort/filter. Date-only ISO, timestamp UTC ISO, monetary integers centavos, status enums as in schema. Never return password hash, token hash, internal paths or SQL errors. Expose CSRF token only to appropriate same-origin session; design exact mechanism before auth implementation.

## Routes

The local server serves the Phase 7A authentication pages and protected portal entry pages alongside the existing APIs. Diagnostics are local and public by design. Unknown application routes return a JSON `404`.

Management access below means an active Provider or Owner. Capitalized Owner refers to the staff role. Resource ownership means the signed-in user owns the specified record.
| Method/path | Access | Behavior |
|---|---|---|
| GET / | Public | Redirect to sign-in or the signed-in account's portal |
| GET /login, /register, /activate | Public | Sign-in, Student registration, or invited Provider activation. Signed-in accounts go to their portal. |
| GET /student/ | Student | Student portal entry with server-side access check |
| GET /provider/ | Management | Shared Provider and Owner portal entry with server-side access check |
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
| GET /api/books/{id}/cover/{version} | Signed in | current cover with the book detail access rules |
| POST /api/provider/books | Management | title, author, priceCentavos, stockOnHand, optional metadata/restockDate |
| PATCH /api/provider/books/{id} | Management | partial update of catalog metadata or price |
| POST /api/provider/books/{id}/stock | Management | new physical count, reason; checks reservations |
| PATCH /api/provider/books/{id}/restock | Management | restockDate (nullable) |
| POST /api/provider/books/{id}/archive | Management | archive (reason); preserves history |
| POST /api/provider/books/{id}/restore | Management | restore listing |
| PUT, DELETE /api/provider/books/{id}/cover | Management | upload, replace, or remove a normalized PNG cover |
| GET /api/study-plans | Student | own plans + computed C++ recommendations |
| POST /api/study-plans | Student | bookId, deadlineDate, studyDays, confirmedExtensionDays, extensionNote |
| GET /api/study-plans/{id} | Student who owns the plan | plan inputs, linked book summary, and current recommendation |
| GET /api/study-plans/{id}/recommendation | Student who owns the plan | current C++ recommendation |
| PATCH /api/study-plans/{id} | Student who owns the plan | partial update of academic inputs |
| DELETE /api/study-plans/{id} | Student who owns the plan | remove the personal plan only |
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
| GET /api/provider/students/{id}, /api/provider/students/{id}/orders | Management | operational profile and paginated order history |
| GET /api/notifications, /api/notifications/unread-count | Signed in | own notifications and unread count |
| POST /api/notifications/{id}/read, /api/notifications/read-all | Signed in | mark one or all own notifications read |
| GET, PATCH /api/profile/notification-preferences | Signed in | optional account notification preferences |
| GET /api/owner/staff, /api/owner/staff/audit | Owner | staff accounts and access audit |
| GET, POST /api/owner/staff/invitations | Owner | list invitations or issue a Provider invitation |
| POST /api/owner/staff/invitations/{id}/revoke | Owner | revoke a pending invitation |
| POST /api/owner/staff/{id}/access | Owner | disable, restore or revoke a staff account |
| POST /api/auth/staff/activate | Invited Provider | activate through email, invitation secret and new account credentials |

Optional later: restock subscriptions, announcements, account recovery. Document contracts before implementation; no nonfunctional controls in real mode. `/api/database` remains isolated Phase 0 smoke test only, not public production API.

## Phase 6B account API

- Use `http://127.0.0.1:8080` or the configured loopback port. Every account API and access-check request requires the configured `Host`. Every write requires the exact matching `Origin`. JSON writes also require `Content-Type: application/json`. Cross-origin API access is unsupported.
- Valid registration returns `201 {"data":{"account":{...}}}`. It creates an active Student account and does not start a session. Duplicate email or student ID returns generic `409 ACCOUNT_CONFLICT`. Registration rejects role, identity-verification, and permission fields. Email and school affiliation remain unverified.
- Login returns `200 {"data":{"account":{...},"destination":"/student/","csrfToken":"..."}}` and sets the HttpOnly session cookie. Provider and Owner destinations are `/provider/`. Unknown, disabled, and incorrect credentials share `401 INVALID_CREDENTIALS`. `GET /api/auth/me` returns the same data shape for a valid session without rotating its cookie. `csrfToken` is request protection and must be kept in page memory. The session bearer token is delivered only by cookie.
- The account fields are `id`, `role`, `fullName`, `email`, and `appearance`. Student responses also include `studentId`, `course`, `yearLevel`, and `section`. `PATCH /api/profile` returns `data.account`. Students can change name, course, year, and section. Providers and Owners can change their display name. Email, student ID, role, and account status are read-only.
- Cookie-authenticated writes require the session's `X-CSRF-Token` header. `GET` and `PATCH /api/profile/appearance` return `data.appearance`. Logout accepts an empty body. Logout and password change return `204` and clear the cookie. Password change requires the current password and revokes every session for that account.
- The JSON access checks at `GET /student/`, `/provider/`, and `/provider/staff/` return `data.access` for Student, management, and Owner access respectively. They verify role and account status on the server. Unauthenticated JSON requests return `401`. Disallowed roles or failed origin/CSRF checks return `403`.
- For JSON endpoints, malformed input returns `400`, oversized bodies `413`, unsupported content types `415`, invalid fields `422`, and throttling `429` with `Retry-After`. Text limits are 120 characters for name and course, 64 for student ID and section, and 32 for year level. Trim outer ASCII spaces from profile strings. Use email addresses with ASCII local parts and DNS-style domain labels, trim surrounding ASCII spaces, and lowercase ASCII letters. Quoted local parts and internationalized email local parts are deferred. Preserve student ID case and reject `@`, with no institution-specific format or domain requirement.
- Password policy uses 15–256 Unicode scalar values and at most 1,024 UTF-8 bytes. Spaces are allowed, control characters are rejected, and passwords are neither normalized nor truncated.

## Phase 7A browser authentication

- Browser requests for `/student/` and `/provider/` include `text/html` in `Accept`. These requests receive the authorized page, `303` to `/login` for a missing, expired or revoked session, or an HTML `403` for an active account with the wrong role. The response varies by `Accept`. Existing JSON access checks remain available. `/provider/staff/` is a JSON access check only.
- The browser forms use the same JSON contracts. The activation body contains `email`, `secret`, `fullName` and `password`. Registration and activation return `201` and direct the user back to sign-in. Login uses the server's portal destination. An expired or revoked session returns `401 AUTH_REQUIRED` on authenticated API calls and the browser moves to `/login`.
- The browser recovers the CSRF value through `GET /api/auth/me` after a reload and keeps it in memory. After a `CSRF_REJECTED` response it refreshes the session and retries the rejected write once. Sign-out revokes the current cookie through `POST /api/auth/logout`. Appearance changes in a portal save through `PATCH /api/profile/appearance`.
- Crow embeds the approved pages and their named stylesheets and scripts. This allowlist does not include the development landing page, prototype controls, repository files or database files.

## Phase 7B Student portal

- The Student dashboard uses `GET /api/auth/me` for the greeting and `GET /api/study-plans` across all pages for recommendations and deadline counts. It uses `GET /api/orders?pageSize=3` for recent orders and the filtered `pagination.total` for Active and Ready for pickup counts. There is no `/api/student/dashboard` endpoint.
- Checkout displays the server quote, including `error.quote` on `PRICE_CHANGED`, before sending accepted prices. The tab keeps the last submitted payload and idempotency key so an unconfirmed submission can be retried unchanged after reload. The cart is scoped to the signed-in account and stores no session credentials.
- Catalog and order history use server-side filtering and paging. Plans show C++ recommendations alongside existing orders and pickups. A timely reservation takes priority in the displayed guidance. The Student profile page shows a read-only summary. Account editing and notifications are available through the Phase 7D controls.

## Phase 7C management portal

- The management overview uses `GET /api/provider/dashboard` for operating totals, recent orders, and stock alerts. It uses paginated order, catalog, and pickup reads for the pending and ready queues, catalog total, and upcoming pickups. Reports show server-calculated period activity separately from current stock and queues.
- The inventory dialog submits an optional `expectedStockOnHand` with `POST /api/provider/books/{id}/stock`. A changed physical count returns `409 STOCK_CHANGED` before adjustment. The server still checks current reservations before saving.
- Management order details include `pickupRevision`. It is zero when there is no recorded revision. The pickup form interprets the entered date and time as UTC+08:00, submits a UTC timestamp, and includes `expectedPickupRevision`. A revision mismatch returns `409 PICKUP_CHANGED` before updating the schedule. Older clients can omit the precondition.
- Staff accounts, invitations, and audit history use the Owner-only APIs. A newly issued code is shown once in the current dialog. Closing it clears the code from the page. Provider activation still requires the invited email and code on `/activate`.

## Phase 7D account settings and refresh

- Live portal requests include the optional `X-BookTimer-Account` header. It expresses the page’s expected account ID. The server compares it with the account authenticated by the cookie and returns `409 ACCOUNT_CHANGED` on mismatch before returning private data or applying a write. The header grants no access. API clients that omit it keep the existing behavior.
- Portal settings use the existing profile, password, appearance, and notification preference endpoints. Student settings offer `restockAlerts`. Provider and Owner settings offer `inventoryAlerts`. The other preference keeps its stored value. Changing a password ends the session and requires a fresh sign-in.
- Visible tabs check the notification count and the current operational view about every 15 seconds. An open feed gets a page including the count in one request. Refresh pauses in hidden tabs and backs off to 30, 60, and 120 seconds after transient failures. Business forms and checkout stay intact during background checks. The browser refreshes after confirmed writes and when returning to a tab.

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

## Phase 7E book covers

- Management sends `PUT /api/provider/books/{id}/cover` with `Content-Type: image/png` and raw PNG bytes. The limit is 5,000,000 bytes and 2048 pixels on either axis. `DELETE` on the same route accepts an empty body. Both use the existing session, role, origin, and CSRF checks and return the current book in `data`. Normal catalog JSON writes reject cover paths and upload bytes.
- `coverUrl` is either null or a same-origin versioned URL at `GET /api/books/{id}/cover/{version}`. It uses the same access rules as book detail, including the archived-book exception for Students with a linked plan or order. Missing and superseded images return 404. The browser falls back to the approved placeholder. Image responses use `image/png`, `nosniff`, same-origin resource policy, and `no-store`.
- The server validates PNG framing and CRCs, checks dimensions before decoding, and re-encodes pixel data and transparency as a normalized still PNG. Metadata and the original filename are excluded from persisted files. The application accepts one decode at a time. Crow also stops buffering request bodies above the 6,000,000-byte transport ceiling before route dispatch.
- A replacement uses a new server-generated token. After the normalized file is written, SQLite updates the reference and records a cover audit event in one transaction. Failed writes keep the previous reference. Successful replacement or removal retires the previous file after commit. Archiving leaves the cover and all history intact.
- Live text controls count Unicode scalar values, matching server limits. Outer ASCII spaces are trimmed from profile and other text fields. Passwords retain their entered characters. Multiline fields count normalized line endings as single characters where the endpoint accepts them.

## Phase 6D study-plan API

All routes require an active Student session and the configured loopback `Host`. Writes also require the matching `Origin` and the session's `X-CSRF-Token`. The JSON object limit is 8,192 bytes. Send JSON with `Content-Type: application/json`.

- Create requires positive integer `bookId`, `deadlineDate` as a valid `YYYY-MM-DD` date from `1900-01-01` through `2099-12-31`, and integer `studyDays` from 0 through 10,000. Optional `confirmedExtensionDays` is an integer in the same range and defaults to zero. Optional `extensionNote` is one line of up to 240 characters. Use `null` or blank text to clear it.
- Students can record the total extension days already confirmed outside BookTimer for their own plan. PATCH replaces this total rather than adding to it. Preserve the original deadline and set the extension total to zero if the entered deadline already includes the extension. Institution-side verification and approval are deferred. An extension note is descriptive and has no effect on the calculation.
- Create returns `201` with a plan in `data` and a `Location` header. A duplicate student/book combination returns `409 PLAN_EXISTS`. A missing or archived book returns `404` when creating a plan. Existing plans survive book archiving and can still be read, edited or removed.
- List returns `200` with `data` and `pagination`. It supports `page` and `pageSize`, defaults to page 1 with 20 records, and caps page size at 100. Plans are ordered by original deadline then ID. The count and results contain only the signed-in student's records. An empty list returns `data: []`.
- Detail and PATCH return `200` with a plan in `data`. Plan fields are `id`, `bookId`, `deadlineDate`, `studyDays`, `confirmedExtensionDays`, `extensionNote`, `createdAt`, `updatedAt`, `book`, and `recommendation`. The `book` summary includes `id`, `title`, `author`, `available`, `stockStatus`, `archived`, and `coverUrl`. The plan's book ID and student ownership are immutable. PATCH accepts at least one academic field and preserves omitted fields.
- The recommendation endpoint returns `200` with the recommendation in `data`. Its fields are `bookId`, `originalDeadline`, `confirmedExtensionDays`, `effectiveDeadline`, `studyDays`, `referenceDate`, `latestBuy`, `slackDays`, `availableStock`, `restockDate`, `action`, `reasonCode`, `reason`, `overdue`, `warnings`, `archived`, and `fulfillment`. The server computes the current Manila date and reads catalog availability, archive status, and the restock estimate on every request. A missing restock is `null`. Current-time injection is available to the C++ test function only.
- `action` is `BUY_BY`, `BUY_NOW`, `WAIT_FOR_RESTOCK`, or `USE_ALTERNATIVE`. `reasonCode` identifies the rule independently of the display text in `reason`. Negative `slackDays` sets `overdue` and adds `INSUFFICIENT_STUDY_TIME`. `WAIT_FOR_RESTOCK` adds `RESTOCK_ESTIMATE`. The live `fulfillment` object below describes existing orders separately from the new-purchase recommendation.
- Delete accepts an empty body and returns `204`. A plan owned by another student returns the same `404 NOT_FOUND` as a missing plan. Invalid fields return `422 VALIDATION_ERROR`. Malformed JSON or a DELETE body returns `400`. Missing sessions return `401`. Disallowed roles, origin, or CSRF return `403`.

## Phase 6E order and pickup API

Every request requires the configured loopback `Host` and an active session. POST and PUT also require the matching `Origin` and `X-CSRF-Token`, including the quote request. The JSON body limit is 8,192 bytes.

### Checkout and retries

- `POST /api/orders/quote` accepts `{"items":[{"bookId":12,"quantity":2}]}`. `200 data` has `items`, `totalCentavos`, and `paymentMethod: "PAY_ON_PICKUP"`. Each item gives `bookId`, `quantity`, `title`, `author`, `unitPriceCentavos`, `lineTotalCentavos`, and `available`.
- `POST /api/orders` requires `expectedUnitPriceCentavos` on each item and `idempotencyKey` at the top level. There must be 1–50 distinct titles and 1–100 copies per item. Accepted price inputs use integer centavos from 0 to 100,000,000. The server computes totals and rejects duplicate items and unknown fields. It creates a `PENDING` order with `201` and `Location: /api/orders/{id}`. Submitting creates no reservation.
- The key uses 16–128 ASCII letters, digits, hyphens or underscores. A UUID works. Upon successful submission it binds to the Student, checkout operation, book IDs, quantities and accepted prices for the order's lifetime. The order of item lines is immaterial. An identical retry returns `200` with the same order ID and location, original snapshots and current status. A changed payload returns `409 IDEMPOTENCY_CONFLICT`, including after restart.
- Changed prices on an otherwise orderable selection return `409 PRICE_CHANGED` with `error.quote` in quote format. Display it and have the Student explicitly accept the new prices. Failed submissions bind no key, so the revised request can reuse the key. Missing books return `404 BOOK_NOT_FOUND`. Archived books or shortages return `409 BOOK_ARCHIVED` or `409 OUT_OF_STOCK` and `error.bookId`. Confirmation rechecks archive state and availability.

### Order reads and transitions

- `GET /api/orders` lists the Student's own orders. `GET /api/provider/orders` is the management list. Both roles can use `GET /api/orders/{id}`. Another Student's order returns the same `404 NOT_FOUND` as a missing order.
- Order lists use `page` and `pageSize`, defaulting to 1 and 20 with a maximum size of 100. They sort by newest creation time then descending ID. `status` accepts an exact order enum, `ACTIVE`, or `ALL`. Both lists accept inclusive Manila dates `from` and `to` as `YYYY-MM-DD` from 1900 through 2099. Management `q` is a literal ASCII case-insensitive search of order reference, Student name or number, and snapshot title. Use `status=PENDING` for a pending queue.
- Responses carry `id`, `orderRef`, `status`, `createdAt`, `updatedAt`, `completedAt`, `paidAt`, `paymentMethod`, `paymentStatus`, `totalCentavos`, `amountPaidCentavos`, `amountDueCentavos`, `items`, `pickup`, `canCancel`, and `cancellationOrRejectionReason`. Each item contains `bookId`, `titleSnapshot`, `authorSnapshot`, `quantity`, `unitPriceCentavos`, and `lineTotalCentavos`. Detail adds chronological `history`. Management also receives a minimal `student` object and `actorUserId` in history.
- Student `POST /api/orders/{id}/cancel` accepts an empty body or `{"reason":"..."}`, for their own `PENDING` or `CONFIRMED` order. Management `POST /api/provider/orders/{id}/transition` requires `expectedStatus` and `targetStatus`. Successful mutations return `200` with updated detail. Management cancellation or rejection requires a reason up to 400 characters. A stale or disallowed transition returns `409 INVALID_TRANSITION`.
- Management can confirm or reject `PENDING`, move `CONFIRMED` to `PREPARING`, move `CONFIRMED` or `PREPARING` to `READY_FOR_PICKUP` with a complete pickup, and complete `READY_FOR_PICKUP` after collection and payment. A missing required pickup returns `409 PICKUP_REQUIRED`. Management may cancel any active status. Cancelling `PREPARING` or `READY_FOR_PICKUP` is a reasoned operational exception. `COMPLETED`, `CANCELLED`, and `REJECTED` are terminal.
- Confirmation reserves all items atomically. Completion consumes physical stock and reservations and records payment for the original total, including zero. Cancelled and rejected orders retain the original total with zero due. Checks, status, stock, payment, and audit writes commit together.

### Pickup and study-plan fulfillment

- `PUT /api/provider/orders/{id}/pickup` requires `scheduledAt` in UTC `YYYY-MM-DDTHH:MM:SSZ` and `location` (160 characters), with optional `instructions` (400 characters). Convert Manila date and time to UTC before submitting. Accept Manila dates from 1900 through 2099. A time earlier than the server clock returns `422 PICKUP_IN_PAST`. Assign or reschedule in `CONFIRMED`, `PREPARING`, or `READY_FOR_PICKUP`. Previous and new values are in order history. An identical assignment creates no new event.
- `GET /api/provider/pickups` lists active scheduled reservations, sorted by pickup time then ID. `status` accepts `upcoming` (default), `overdue`, or `all`. The `from` and `to` filters apply to Manila pickup dates. A pickup includes `scheduledAt`, `localDate`, `localTime`, `timeZone`, `location`, `instructions`, and `state` (`UPCOMING`, `OVERDUE`, `INACTIVE`, or `UNKNOWN` for an invalid legacy schedule). An overdue pickup retains its reservation.
- Study-plan `fulfillment` contains `hasPendingOrder`, `hasReservedOrder`, `hasUnscheduledReservation`, `hasOverdueReservation`, `earliestPickupDate`, `hasTimelyScheduledReservation`, `latePickup`, `completedSincePlanCount`, and `latestCompletedAt`. Only the Student's relevant orders contribute. A future pickup on `latestBuy` is timely. An elapsed pickup is overdue even on the same Manila day. A late earliest future pickup adds `LATE_PICKUP`. Missing and overdue schedules have separate flags. Completed orders are counted from plan creation onward and do not have outstanding pickups.
- Phase 7 can show the raw new-purchase `action` separately from fulfillment. A timely reserved pickup is a reason to guide the Student toward collection. Pending requests do not guarantee acquisition. Completed acquisitions are context for the Student to review. An archived title can still have a viable existing reservation.

Student and management frontends should refresh data on focus, after writes, and periodically while visible.

## Phase 6F management services

### Staff access and activation

- Staff, invitation and audit lists use `page` and `pageSize` with defaults of 1 and 20 and maximum size 100. Invitation `status` accepts `PENDING`, `EXPIRED`, `ACCEPTED` or `REVOKED`. Staff status is `ACTIVE`, `DISABLED`, or `REVOKED`. Audit entries include actor, account or invitation, action, time and reason where applicable.
- `POST /api/owner/staff/invitations` accepts `{"email":"provider@example.test"}` and returns `201` with `data.invitation` and `data.secret`. The one-time secret is 64 hex characters from 256 random bits. Share it privately with the intended recipient. The server returns it only on creation and stores a namespaced digest. Use a JSON body at activation and keep the secret out of URLs, logs and browser storage. The default expiry is 24 hours, configurable at process start via `BOOKTIMER_INVITATION_HOURS` (1–168).
- An email already associated with any account or an unexpired pending invitation returns `409 INVITATION_CONFLICT`. Expired or revoked invitations permit reinviting an unused email. If someone registers that email before activation, the invitation cannot change their role. `POST /api/auth/staff/activate` accepts `email`, `secret`, `fullName` and `password`, checks Origin and applies the existing Argon2id password policy and authentication work limit. It returns `201` with a Provider account. Sign in normally to establish a session. Unavailable invitations return generic `400 INVITATION_INVALID`. Manual handoff establishes possession of the secret. Email delivery and institutional identity verification remain deferred.
- Invitation revocation takes a nonblank `reason` of up to 400 characters and applies to a pending invitation. Staff access takes `action` (`DISABLE`, `RESTORE` or `REVOKE`) and the same reason field. Disabling temporarily blocks access. Restore requires a disabled, unrevoked account and a new sign-in. Revocation is permanent in the API and retains the role and historical account. Any action that would remove the last active Owner returns `409 LAST_ACTIVE_OWNER`. Access checks, session revocation, audit and security notification commit together.

### In-app notifications

- Feed `GET /api/notifications` uses `page`, `pageSize` and optional `unread=true|false`. The response contains `data`, `pagination`, and the account-wide `unreadCount`. Entries include `id`, `type`, `title`, `message`, `orderId`, `bookId`, `createdAt`, `readAt`, and `read`. Order and book references are nullable. `GET /api/notifications/unread-count` returns `data.unreadCount`.
- The two read POSTs accept an empty body and return `204`. A missing or other account's notification returns `404`. Repeated read calls preserve the first read timestamp.
- `GET /api/profile/notification-preferences` returns `restockAlerts` (default false) and `inventoryAlerts` (default true). PATCH accepts either or both JSON booleans. Optional flags apply to restock and low-stock/out-of-stock events. Essential order, pickup, and account-security events are always enabled.
- Active Providers and Owners get order submission and Student cancellation. Students get confirmation, rejection, preparation, readiness, management cancellation, pickup assignment and revision, and completion for their own orders. Both audiences get relevant missed pickups. Security notices go to the affected account. Inventory notices reach opted-in active management when available stock moves into low or out-of-stock. A restock notice goes to opted-in active Students with a plan for the active book whose effective deadline has yet to pass. Restock requires available copies to move from zero to positive through a physical stock change or reservation release. Estimated dates and re-listing alone do not trigger alerts.
- Feed and unread-count polling evaluate up to 32 overdue active pickup schedules in an immediate transaction. Each schedule revision can produce one missed event per recipient. After downtime, successive polls process any backlog that still has active reservations. A replaced or terminal schedule leaves the pending queue. Evaluation changes neither order status nor stock.

### Directory and reporting

- Management lists Students with `q` (literal ASCII-case-insensitive name or Student ID search), `course` and `yearLevel` (exact ASCII-case-insensitive filters), `page` and `pageSize`. Results sort by name, Student ID, then numeric ID. Profile fields are `id`, `studentId`, `fullName`, `course`, `yearLevel`, `section` and `active`. The order-history route accepts the existing order date, status and page filters for that Student only.
- `GET /api/provider/reports` accepts inclusive Manila `from` and `to` dates in 1900–2099. It defaults to the previous 29 calendar days and today, or 29 days before the supplied end date. Dates are converted to a half-open UTC range. `period` includes realized revenue, paid and legacy-paid counts by payment timestamp, new orders by creation time, completed orders by completion time, and cancellations and rejections by status-event time. `popularBooks` groups completed and paid sales in that payment range by book ID and sold quantity. `page` and `pageSize` page that grouping.
- `current` reports live pending and active counts, physical, reserved and available stock, numbers of low and out-of-stock active titles and upcoming and overdue pickups. Current inventory includes archived stock in physical and reservation totals. `inventoryAlerts` returns up to 20 low or out-of-stock active titles, ordered by available copies, title and ID. Use the catalog filters for the full alert list. `GET /api/provider/dashboard` returns current metrics, today's Manila metrics, five recent orders and the same inventory alerts.
- Realized sales require a completed and paid order. Prefer the payment row's amount and timestamp where it exists. For a valid legacy paid order without a row, use its original total and paid timestamp once. The report exposes the legacy count. No historical payment actor is inferred.
