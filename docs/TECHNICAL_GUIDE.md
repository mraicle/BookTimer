# BookTimer architecture and defense guide

## System layout

~~~mermaid
flowchart LR
  Browser["Browser with HTML, CSS and vanilla JavaScript"] -->|"Same-origin HTTPS in a future deployment<br/>Loopback HTTP in the local release"| Crow["C++ Crow server"]
  Crow --> Auth["Authentication and role gates"]
  Crow --> Schedule["Academic scheduler"]
  Crow --> Orders["Order, inventory and pickup services"]
  Crow --> Covers["PNG validation and cover routes"]
  Auth --> DB[("SQLite")]
  Orders --> DB
  Schedule --> DB
  Covers --> DB
  Covers --> Files["Private cover directory"]
  Orders --> Notices["Transaction-linked notifications"]
  Notices --> DB
~~~

Crow serves the allowlisted frontend assets embedded by CMake. Live JavaScript sends same-origin JSON requests except for binary cover uploads. SQLite holds the application records. The C++ server verifies roles, ownership, inventory, prices, and state transitions. Python is development tooling for API checks and Edge browser automation.

## Request and persistence flow

~~~mermaid
sequenceDiagram
  participant S as Student browser
  participant B as BookTimer C++
  participant D as SQLite
  participant P as Provider browser
  S->>B: Ask for a quote
  B->>D: Read current price and availability
  S->>B: Submit accepted prices with an idempotency key
  B->>D: Save pending order, item snapshots, key and notification
  P->>B: Confirm order
  B->>D: Reserve all lines and record the transition in one transaction
  P->>B: Assign pickup and mark ready
  S->>B: Automatic refresh reads orders and notifications
  P->>B: Complete after handover and payment
  B->>D: Deduct physical and reserved stock and record payment
~~~

For an order of two copies at ₱350.01 each, the server multiplies **35,001 centavos × 2 = 70,002 centavos**. If the price changes before submission, the Student reviews the updated quote. A successful submission preserves the accepted price. Its key and canonical item list let a retry return the original order, while a different payload using the same key is rejected.

For seven physical copies, a Pending order for two leaves seven available. Confirming it changes the counts to seven on hand, two reserved, and five available. Completion changes them to five on hand, zero reserved, and five available. Cancelling a reservation without fulfillment releases the reserved count and leaves physical stock unchanged.

## Academic scheduling

All dates are calendar dates. Today comes from the server’s Manila calendar. A confirmed extension is entered by the Student after confirmation outside BookTimer.

- **Effective deadline** = original deadline + confirmed extension days.
- **Latest buy date** = effective deadline − required study days.
- **Slack** = latest buy date − today in whole days.

For an original deadline of December 20, a two-day extension, and five study days, the effective deadline is December 22 and the latest buy date is December 17. On December 15 the slack is two days. On December 17 it is zero. On December 18 it is −1, and the recommendation carries a warning about the shortened preparation window.

| Conditions | Recommendation |
|---|---|
| Stock is available and today is before latest buy | **Buy by** the latest buy date |
| Stock is available and today is on or after latest buy | **Buy now** |
| Stock is unavailable and a restock is expected from today through latest buy | **Wait for restock** |
| Other out-of-stock cases, or an archived book | **Use an alternative** |

On December 15 in the example, available stock yields **Buy by December 17**. With zero stock, a December 17 estimate yields **Wait for restock**. A December 18 estimate yields **Use an alternative**. A timely reservation is separate fulfillment information, so the Student interface can recommend using the reserved pickup.

## Functions each group member should be able to explain

| Topic | Source and entry points |
|---|---|
| Server and access | [routes.cpp](../backend/http/routes.cpp) wires Crow. [request_support.cpp](../backend/http/request_support.cpp) uses SessionRequest and protected_token. [accounts.cpp](../backend/auth/accounts.cpp) implements authentication, permissions and revocation. |
| Passwords and cookies | [security.cpp](../backend/auth/security.cpp) uses libsodium to hash and verify passwords and derive session digests and CSRF tokens. Sessions are time-limited, with opaque bearer values in HttpOnly cookies and digests in SQLite. |
| Scheduling | [schedule.cpp](../backend/scheduler/schedule.cpp) contains calculate and evaluate_pickups. [study_plans.cpp](../backend/scheduler/study_plans.cpp) combines saved inputs, stock, and order context. |
| Orders and inventory | [orders.cpp](../backend/orders/orders.cpp) contains submit_order, transition_order, and apply_inventory. Explain the persistent idempotency key, price snapshots, reservation checks, and rollback. [pickups.cpp](../backend/orders/pickups.cpp) handles pickup revisions. |
| Notifications | [notifications.cpp](../backend/notifications/notifications.cpp) persists account-scoped notices and event keys. [portal-services.js](../frontend/live/portal-services.js) handles periodic refresh, focus, hidden tabs, and retry backoff. |
| Covers | [covers.cpp](../backend/catalog/covers.cpp) validates and normalizes PNGs with libpng. [catalog_routes.cpp](../backend/http/catalog_routes.cpp) enforces authorized access and commits the file reference before retiring a previous image. |
| Persistence and maintenance | [migrations.cpp](../backend/database/migrations.cpp) implements initialize_database and validates snapshots. [windows.cpp](../backend/maintenance/windows.cpp) snapshots, verifies, stages, and recovers portable installations under an exclusive Windows file lock. |
| Packaging and tests | [Package-Windows.ps1](../packaging/windows/Package-Windows.ps1) builds and audits dependency imports. [launcher.cpp](../packaging/windows/launcher.cpp) resolves relative application paths and supervises loopback startup. [tests](../tests) includes CTest, Python API tests, Edge browser workflows, and portable-package reviews. |

Review authentication, role gates, stock rollback, and migration tests with synthetic accounts. The application records payment upon pickup. Staff invitations are shared manually. Email delivery, institutional verification, verified password recovery, and public hosting remain deferred.
