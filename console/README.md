# BookTimer Console Edition

**After Hours** · Every page counts.

Phase C3 packages and verifies the persistent Console Edition. Two processes on the same computer can sign in independently and see relevant commits in the After Hours interface.

## Portable Windows release

Extract the Windows x64 ZIP into a writable local folder. Keep the executable and both DLLs together. Use **Start BookTimer.cmd** for normal operation, **Set Up Provider.cmd** to create the initial Provider, and **Start Demo.cmd** for a fresh two-window fictional rehearsal. The release uses the Windows Universal CRT and Windows console APIs. Windows Terminal is the preferred host. Keyboard navigation works on hosts that do not report mouse events. The supplied **Quick Start.txt** covers common startup and database problems.

The launcher prints generated Provider and Student credentials for that rehearsal. Rerunning it is the safe reset and creates a fresh isolated database. Use `booktimer-console.exe --open-demo RUN-ID` to reopen an earlier run. [Presentation walkthrough](PRESENTATION.md)

Use [Building the academic source submission](BUILDING.md) to build from the separate source ZIP or reproduce both release archives and their checksums. The source ZIP contains the Console Edition project and the Windows packaging scripts.

## Build and run

Use PowerShell with the existing MSYS2 UCRT64 toolchain on your path. This build pins SQLite **3.54.1**, libsodium **1.0.22**, and [FTXUI **v7.0.3**](https://github.com/ArthurSonzogni/FTXUI/releases/tag/v7.0.3). The verified compiler is GCC 16.2.0. The initial configure retrieves the pinned FTXUI source with Git. The executable runs offline and uses the existing UCRT64 DLLs.

```powershell
cmake -S console -B console/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build console/build --parallel 5
ctest --test-dir console/build --output-on-failure
.\console\build\booktimer-console.exe --setup-provider
```

Choose **Set up Provider** and create the initial account. Subsequent launches use `.\console\build\booktimer-console.exe`. The public registration form creates Students. Usernames use 3–32 ASCII letters, digits, dots, underscores or hyphens and are matched without regard to letter case. Passwords use 15–128 bytes. The form masks them, and the database stores a salted Argon2id hash. Each running process has its own signed-in account. Log out from the portal navigation or press Esc.

## Data location and rehearsal options

| Option | Behavior |
| --- | --- |
| Standard launch | Uses `console-data/booktimer-console.sqlite3` beside the executable, regardless of the working directory. New databases start with zero titles and orders. |
| `--db PATH` | Resolves the explicit path to an absolute path. Give both processes the same path for a shared rehearsal. |
| `--demo-data` | Seeds fictional books once in a separate `booktimer-console-demo.sqlite3` database by default. With `--db`, choose a different file from your normal database. Pass the flag every time you open that demo database. You create its accounts through the same forms. |
| `--demo-date YYYY-MM-DD` | Sets the date used by the planner and pickup validation. Both rehearsal processes should use the same date. Standard launches use the current calendar date in Manila. |
| `--reduced-motion`, `--ascii` | Starts with static artwork or ASCII symbols. Settings can also change these for the running process. |

Keep the database on a writable local filesystem. The Console Edition identifies its database with a distinct application ID and schema version. To make a copy, close all instances before copying the database and any remaining journal sidecars, or use SQLite's online backup API while it is live. Direct access to the database file is outside the security boundary of this classroom application. Local filesystem access controls who can read or alter it directly.

## Two-window demonstration

Use two terminal windows at the repository root. Run the following first in A and then in B with the same path. Supply fictional names and separate passwords through the forms.

```powershell
# A, for an isolated first run
$db = Join-Path (Resolve-Path .\console\build) 'classroom-c2.sqlite3'
.\console\build\booktimer-console.exe --db $db --setup-provider

# B, in a separate terminal
$db = Join-Path (Resolve-Path .\console\build) 'classroom-c2.sqlite3'
.\console\build\booktimer-console.exe --db $db
```

1. In A, create the Provider account and sign in. In B, choose **Register as Student**, then sign in and open **Books**.
2. Add a title with two copies in A's **Inventory**. Watch the title appear in B. For an input-preservation check, type part of the title into B's search before adding it.
3. In B, choose **Create Study Plan**, enter a deadline and day counts, and save. Use **Saved plans** in the planner to reopen, edit or remove it.
4. Open **Orders** in A. In B, return to **Books**, order one copy and accept the price in the dialog. Watch the pending order appear in A.
5. Confirm the order in A. B reports **Confirmed** and the catalog has one available copy. In A, open the pickup form, assign a date, Manila time and location, and save. Watch B's selected order show the pickup details.
6. In A, mark the order ready. Confirm **Complete pickup** after collection and payment. Both order details report the recorded payment. A's inventory shows one physical copy, zero reserved and one available.
7. Close both applications. Reopen them with the same `--db` path, sign in again, and inspect the plan, order, pickup, payment, and inventory.

The planner uses `adjusted deadline = original deadline + confirmed extension`, `latest buy = adjusted deadline - study days`, and `slack = latest buy - reference date`. It checks available copies and restock estimates to choose **BUY NOW**, **BUY BY**, **WAIT FOR RESTOCK**, or **USE AN ALTERNATIVE**. The optional demo books paired with `--demo-date 2026-12-10` make it easy to show each branch. Use December 22 and seven study days. Geometry gives BUY BY, Lantern Lab gives WAIT FOR RESTOCK, and Field Guide gives USE AN ALTERNATIVE. Change the Geometry deadline to December 17 for BUY NOW.

## Database and synchronization

| Object | What it holds |
| --- | --- |
| `accounts` | Unique username, display name, role, and password hash. A partial unique index permits one Provider. |
| `books` and `inventory` view | Book details, price in centavos, on-hand stock, and an optional restock date. The view sums reservations from confirmed and ready orders. |
| `plans` | One plan per Student and title. A revision checks stale edits. A removed plan retains its revision so an old form cannot overwrite a recreated plan. |
| `orders` | Student and book references, title, author and price snapshots, quantity, status, revision, and a cancellation or rejection note. |
| `order_submissions` | Maps each student's checkout key to the accepted order. Retrying the same key and quote returns that order. The C3 migration adds the table and preserves existing records. |
| `pickups` and `payments` | At most one pickup and one payment per order. Payment stores the Provider, exact amount, and recorded time. |
| `console_settings` | Marks a database as normal or demo when it is initialized. |

A single worker owns each instance's SQLite connection. It enables foreign keys, requests WAL, and checks [SQLite's `data_version`](https://sqlite.org/pragma.html#pragma_data_version) about every 500 ms. When another connection commits, the worker reads a consistent snapshot. Successful local mutations request a snapshot immediately. The UI retains selection, scroll position and drafts as it applies the snapshot. Argon2id and SQLite execute on the worker, and FTXUI receives the results as events. [SQLite WAL documentation](https://sqlite.org/wal.html)

An immediate write transaction makes each stock or order decision against current records. Pending orders leave stock available. Confirmed and ready orders reserve copies through their status. Cancelling a pending or confirmed order retains its history and releases any reservation. Completion records one payment, deducts physical stock, and releases the reservation in the same transaction. A stale order, price quote, inventory edit, study plan, or pickup edit must be reviewed again before the application accepts it. The planner warns if the earliest future scheduled pickup for its title falls after the latest buy date. [libsodium password hashing documentation](https://doc.libsodium.org/password_hashing/default_phf)

## Interface and source

Tab and Shift+Tab move focus. Enter selects, Esc dismisses dialogs or logs out, and Page Up and Page Down scroll compact views. Menus, forms, and calendars support the mouse. On Student Home, hover over the plant or click it. The window artwork on Student Home and the sign-in screen responds to star hover and window clicks. Reduced motion keeps it still. Live book and order changes briefly highlight affected rows. The captures in `screenshots/` show the approved C1 design before authentication and persistence were connected.

| Files | Responsibility |
| --- | --- |
| `src/main.cpp` | Reads the launch options and resolves the database beside the executable. |
| `src/schema.sql`, `src/store.*` | Define the database tables and indexes. The store validates accounts, reads snapshots, and applies prepared statements in transactions. |
| `src/async_store.*` | Runs the database and authentication work, checks for external commits, and hands snapshots back to FTXUI. |
| `src/state.*`, `src/schedule.*` | Represent a read-only database snapshot plus UI drafts, format values, and calculate recommendations with standard calendar arithmetic. |
| `src/ui.*`, `src/student.cpp`, `src/provider.cpp` | Render controls and connect them to the worker without blocking the UI. |
| `src/artwork.*`, `src/animation.*` | Render the After Hours scenes and schedule elapsed-time animations. |
| `tests/model_test.cpp` | Exercises calendar rules, authentication, isolation, concurrency, stock, payments, locks and persistence. |

## C2 reference measurements

The Windows Release build passed. `ctest --test-dir console/build --output-on-failure --repeat until-fail:3` passed all three runs. The tests include concurrent setup, duplicate usernames, invalid credentials, ownership and role checks, a last-copy race, stale edits, a concurrent completion race, WAL reads during a writer lock, bounded busy errors, and reopening the database.

The local Windows pseudoconsole harness ran with `python -u console/build/verify-c2.py` against two independent executable processes and a new database. It checked unfinished search and planner input, an open calendar during an external update, keyboard and native mouse input, navigation during a writer lock, resizing, and persistence after restarting both processes. The Student shelf continued animating with live polling and used about 1% of one logical core during a three-second idle sample.

| Update | Observed commit to visible | Input to visible |
| --- | ---: | ---: |
| New book | 139 ms | 164 ms |
| New order | 342 ms | 355 ms |
| Confirmation | 401 ms | 425 ms |
| Pickup assignment | 493 ms | 522 ms |
| Completion and payment | 262 ms | 285 ms |

The harness sampled an independent SQLite reader and the receiving application's terminal output roughly every 10 ms. The values describe this test run on a local machine.

Separate checks opened the same installation-local database from two working directories, checked the actual Manila date and ASCII mode, and exercised all four planner outcomes using a new demo database.

## Release limits

C2 is for separate processes on one machine. It loads the catalog and authorized order list into each process, so the polling design is sized for classroom workloads. Checkout uses one title per order. Completion records payment at pickup. Authentication is per process and does not persist a session across restarts. Windows Terminal physical mouse behavior and emulator-specific flicker still need a manual check.

Suggested checkpoint message is `Verify and package BookTimer Console Edition 1.0.0`.
