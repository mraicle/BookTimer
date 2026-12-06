# BookTimer — development roadmap v1.0

## Current state (2026-12-05)
Phase 0 complete: MSYS2 GCC, CMake, Ninja, Asio, SQLite and Crow v1.3.5 verified via `setup-test/`; GET /, /api/health and /api/database returned HTTP 200, with in-memory SELECT 1; server stopped after test. GitHub SSH push successful, checkpoint de0eb67. This is not an application backend. Phase 1 specification package prepared; owner reviews and installs files before declaring checkpoint. No application code authorized by this document.

## Phases and exit criteria
| Phase | Scope | Exit criterion |
|---|---|---|
| 1 | Master specifications and owner review | six docs installed, reviewed, assumptions accepted/adjusted, committed |
| 2 | Shared frontend foundation | CSS tokens, themes, layout, icons, reusable forms/empty/loading/error states, reduced motion; reviewed desktop/mobile |
| 3 | Auth UI prototype | universal email sign-in and student-only registration; theme and validation states; mock behavior explicitly labeled |
| 4 | Student UI prototype | empty catalog, dashboard, plans, catalog/checkout, history/details/cancellation and profile; both themes/device sizes |
| 5 | Shared management UI prototype | dashboard, inventory, orders, pickups, student lookup, reports, and Owner-only staff access previews; explicit mock data and responsive controls |
| 6A | C++ server and persistent database foundation | root CMake app separate from setup-test, allowlisted local static assets, health/readiness, empty SQLite schema and tested migrations and persistence |
| 6B | Authentication and profile foundation | pinned libsodium, Student registration, secure initial Owner provisioning, sessions and CSRF, server-side role checks, own profile/password/appearance API |
| 6C | Book catalog and inventory backend | authenticated catalog and inventory reads, audited management writes, preserved reservations and history, empty default catalog, isolated API tests |
| 6D | Study plans and C++ scheduler | persistent Student-owned plans, live catalog recommendations, and independent tests for pickup timing |
| 6E | Orders and fulfillment | priced snapshots, persistent retry protection, atomic reservations and payments, pickups and live study-plan fulfillment |
| 6F | Management services | Owner-only Provider invitations and staff controls, in-app notifications and preferences, Student lookup, operational and historical reports |
| 7 | Incremental integration | auth first; provider adds book -> student reads -> study plan -> quote/order -> confirmation/reservation -> pickup -> completion/cancellation; actual DB persistence and authorization; reports/notifications; plan and verify Owner-only Staff & Access Management and secure Provider activation; remove mock mode from actual app |
| 8 | Testing and presentation | regression tests, mobile and desktop, light/dark/reduced motion, local restart persistence, security review, demo rehearsal and README; final student UI polish includes singular/plural day labels and compact mobile order filters, public deployment optional only after review |

Phases 3–5 are UI modules in one project, not standalone deployments. Define contracts now so connections are not improvised later. Phase 6/7 may be broken into small vertical slices, approved before each. Avoid building two independent backends. Optional features explicitly deferred if schedule tight. Do not declare a phase complete without actual tests and owner review.

### Catalog handoff

- **Phase 6E** supplies each Student's orders and viable pickup dates to the scheduling engine. When an order is pending and a book is archived, staff can reject the order or restore the title before attempting confirmation again. Existing reservations remain fulfillable.
- **Phase 6F** uses private handoff for one-time invitations. Transactional in-app notifications track order, inventory, security and pickup events. Reports include legacy paid orders once and distinguish date-range counts from current stock and queues.
- **Phase 7** should connect the notification panel and unread badge to authenticated polling, render optional notification preferences, and use the Owner-only staff routes and secure activation form. Keep invitation secrets in page memory and submit them in JSON. Connect directory and report views to the server's pagination and date filters.
- **Phase 7** should map preview filters to the catalog API and support server pagination. In management, the existing “All titles” filter maps to `archived=all`. Use the server's `available` and `stockStatus`, show role-appropriate fields, format nullable fields and date-only values, and convert typed peso amounts to integer centavos before submitting. Wire empty, loading and validation states to real responses. Use the approved local cover fallback for `coverUrl: null` and defer upload controls until a safe decoder and storage design are approved.
- **Phase 7** should populate the study-plan cards and dashboard from the live recommendations and fulfillment context. Preserve the approved layout. Render raw purchase advice separately from a pending request, a reservation with unknown pickup timing, or an existing viable pickup. Connect checkout to quotes and persistent retry keys. Show changed quotes before resubmitting, and use the server's payment and amount-due fields in order details.

## Suggested repository organization (create as needed)
```
BookTimer/
  AGENTS.md
  README.md
  .gitignore
  CMakeLists.txt               # real app, added Phase 6
  docs/                        # five specifications
  setup-test/                  # verified Phase 0, preserved
  frontend/
    auth/ student/ provider/ shared/ assets/
  backend/
    main.cpp routes/ services/ models/ middleware/ scheduler/
  database/
    schema.sql migrations/     # no default sample book seed
  tests/
  data/                        # local runtime only, ignored
  build/                       # generated, ignored
```

Use existing local compiler and pinned Crow. No internet needed during demo after dependencies built and local assets available. Do not use external font/icon CDN. Preserve existing README, add instructions for actual build when ready. Keep `.gitignore` covering nested build directories, local DBs and sidecar files, data/, secrets, logs, generated outputs; verify before committing. Do not stage personal data or SSH keys. Use explicit staged paths, `git diff --cached`, commit/push only by owner. Suggested checkpoint commit: `Finalize BookTimer v1.0 project specifications`.

## Minimum verification suite
- C++ unit tests: four scheduler outcomes, zero/negative slack, boundaries, missing/stale restock, extension, date math.
- Integration: empty catalog, provider create/update/archive, student registration/login/logout, role denial, order quote changes, stale stock, multiple items, simultaneous last-copy confirmation (exactly one succeeds), transactional rollback, student eligible cancellation and stock release, later student cancellation denied, provider cancel/reject, pickup assignment/edit, completion, preserved history, restart persistence.
- Security: unauthorized routes, owner checks, no role escalation, invalid transition, CSRF, password hashing, session expiry/logout, input/SQL injection, XSS, no secrets/logs; rate limits. Test with synthetic accounts only. Public deployment requires separate security and operations review.
- UI: all roles/auth at 320/375/768/1024/1440px, keyboard and focus, both themes/system, contrast and reduced motion, loading/empty/error states, no horizontal page overflow, duplicate-click protection. User reviews screenshots/working pages before further phases.

## Presentation sequence
1. Start the real server locally with README commands; health check. Keep two separate sessions (normal browser and private window) or browser profiles. Show student and provider accounts; no credentials in slides or screenshots.
2. Show fresh empty catalog, add a demonstration title as provider; student refreshes and sees title, price and stock. Use clearly fictional data.
3. Add study plan, explain C++ formula and four outcomes using controlled scenarios; no need for internet. Show relevant `.cpp` code and tests to teacher.
4. Order one or more books, review pricing, pending status. Provider confirms, demonstrates reservation, assigns pickup, marks ready. Student sees updated details. Complete one order, cancel a separate eligible one, verify history and stock release.
5. Restart the application, verify stored data persists. Show mobile layout with browser devtools or trusted LAN demo if explicitly configured. Keep offline fallback and backups. Public link later only if persistent storage and HTTPS supported; not required for web-based classification.

## Open implementation decisions / assumptions for owner review
- Approved: multi-item checkout with one pickup per order, no partial fulfillment, cart limits from current availability, server-side rechecks, price snapshots, and explicit review of changed quotes.
- Required title, author, price, physical stock; optional metadata and cover placeholder, advanced upload optional.
- Providers and Owners share a management portal. Only Owners manage staff access. Students are the only public sign-ups. Confirm secure invitation delivery and initial Owner provisioning details during backend design. Payment recorded on completion, no gateway. Low-stock default 5. No automatic no-show cancellation. Local date zone Asia/Manila. In-app notifications; polling rather than real-time push. Proposed numerical bounds in schema.
- Unknown/past restock -> alternative; archived book unavailable; negative slack warning; confirmed extension only, per approved rule. These clarify edge cases not covered in original diagram.
- libsodium is approved for Phase 6B. Production hosting and HTTPS, institution branding permission, account verification/recovery, and real-data retention still need approval before public or institutional use. Reports/cover upload/restock subscriptions/announcements may be deferred explicitly if necessary.
