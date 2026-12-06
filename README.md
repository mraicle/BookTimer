# BookTimer
A C++ web-based book ordering and academic scheduling system for EARIST students.

## Phase 0 environment check

The `setup-test` directory contains a small C++17 server for verifying Crow, standalone Asio, and SQLite. Run these commands in PowerShell from the repository root. They assume MSYS2 UCRT64 is installed at `C:\msys64\ucrt64` and Git is on your PATH. CMake downloads Crow v1.3.5 from GitHub during the first configuration.

### Configure and build

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
cmake -S setup-test -B setup-test/build -G Ninja `
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe `
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe `
  -DCMAKE_PREFIX_PATH=C:/msys64/ucrt64 `
  -DASIO_INCLUDE_DIR=C:/msys64/ucrt64/include `
  -DCMAKE_BUILD_TYPE=Release
cmake --build setup-test/build
```

The PATH change applies only to the current PowerShell session. The repository's `.gitignore` covers the `setup-test/build/` directory and common SQLite database and sidecar files.

### Start, test, and stop

Start the server in the same PowerShell terminal. It listens only on `127.0.0.1:8080`.

```powershell
.\setup-test\build\booktimer_setup_test.exe
```

Open a second terminal and run these checks. The `-i` flag shows the HTTP status and headers alongside each response body.

```powershell
curl.exe -i http://127.0.0.1:8080/
curl.exe -i http://127.0.0.1:8080/api/health
curl.exe -i http://127.0.0.1:8080/api/database
```

Each route should return `200 OK`. The home page shows **Hello, BookTimer!**. The health endpoint returns `{"status":"ok"}`. The database endpoint opens a fresh in-memory SQLite database, runs `SELECT 1`, and returns JSON with `status` set to `ok`, `database` set to `sqlite`, and `result` set to `1`. The database lives only for the duration of the request.

To stop the server, return to its terminal and press **Ctrl+C**.

## Phase 2 component showcase

Open `frontend/showcase/index.html` in a browser, or run this from the repository root in PowerShell.

```powershell
Start-Process (Resolve-Path .\frontend\showcase\index.html).Path
```

The showcase runs from local files and uses sample data. Use the appearance menu to try Light, Dark, and System. The browser stores only the appearance preference when storage is available. Try validating an empty form, archiving and restoring the sample card, opening a table row, and replaying the loading state. Tab and Escape let you check focus behavior and dismiss open panels or dialogs.

## Phase 3 authentication preview

Open `frontend/auth/login.html` and follow **Create a student account** to try registration, or open `frontend/auth/register.html` directly.

```powershell
Start-Process (Resolve-Path .\frontend\auth\login.html).Path
```

Use **Fill sample details** on either page. Try submitting empty fields, using an invalid email, confirming a different password, and switching appearance. Password recovery guidance is available from the sign-in page.

To preview routing, sign in using a fictional email from the table and the shared sample password `BookTimerDemo!`. Each case reports its intended destination on the same page.

| Email | Intended destination |
|---|---|
| `student@example.test` | Student portal |
| `provider@example.test` | Management portal |
| `owner@example.test` | Management portal with Staff & Access Management |

The prototype runs entirely in the browser. Use fictional details only.

## Phase 4 student portal preview

Open `frontend/student/index.html` directly in a browser, or choose **Open student portal preview** after a fictional student sign-in.

```powershell
Start-Process (Resolve-Path .\frontend\student\index.html).Path
```

The portal starts with an empty catalog, no orders, and no study plans. Open **Preview controls** and choose **Load sample scenario** to try fictional books, all four buying recommendations, and all order statuses. Choose **Reset to empty** to clear the sample activity, or use **Preview catalog error** to try loading and retry. Reloading also resets activity. Appearance is the only preference stored across visits when the browser allows local storage.

To test checkout, add two available books, update a quantity, and select **Review order**. **Preview a price change** makes the first confirmation show an updated quote for another review. Try cancelling a pending or confirmed order and opening the retained order from the **Cancelled** filter.

The adapter uses December 5, 2026 as its fixed Manila preview date. It identifies pickups scheduled after the latest buy date. Before concluding that a student cannot obtain a book in time, the integrated scheduler must consider other viable orders for that title. The cart uses current availability, with server rechecks planned for checkout and confirmation. Submitted sample orders reserve no stock. Rejected orders appear in **All orders**. Email and student ID are read-only in the sample profile.

## Phase 5 management portal preview

Open `frontend/provider/index.html` for the Provider preview. For the Owner preview, use **Preview controls → Simulated role → Owner**. Either role can also use the universal sign-in page with its fictional account above and then choose **Open management portal preview**. Owners reach **Staff & Access Management** from **Profile settings**.

```powershell
Start-Process (Resolve-Path .\frontend\provider\index.html).Path
```

The preview starts without books, orders, or student records. Choose **Preview controls → Load sample scenario** to try multi-item confirmation, an insufficient-stock order, pickup schedules, and terminal history. **Reset to empty** or reload to clear activity. Cover images stay in browser memory, and staff invitations record a fictional status only. The management and student previews have independent data.

### Integration decisions

- Management uses December 6, 2026 as its fixed Manila preview date. Scheduling requires a date, time, and location after order confirmation. Instructions are optional. Past scheduled orders stay actionable until staff reschedule, complete, or cancel them. Confirm pickup time cutoffs and handling of missed collections before integration.
- Report filters count active orders by placement date, completions by payment date, and cancellations or rejections by transition date. Popular books count collected copies. Inventory alerts use current stock. Confirm reporting date semantics with the Owner.
- The API must enforce account status and role permissions, validate stock and price, and apply each reservation, release, payment, and order history update atomically. Staff endpoints still need an activation and invitation delivery contract, session revocation rules, and a transactional last-active-Owner check.
- Confirm production cover storage and validation, inventory bounds, and how viable orders affect late-pickup warnings. Final student UI polish includes singular/plural day labels and compact mobile order filters.

## Phase 6A application server

Run these PowerShell commands from the repository root. The configuration below reuses the Crow `v1.3.5` checkout from Phase 0. Omit the `$crow` line and `-DFETCHCONTENT_SOURCE_DIR_CROW` argument if that checkout is absent. CMake then fetches the same tag from the official Crow repository.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
$crow = (Resolve-Path .\setup-test\build\_deps\crow-src).Path
cmake -S . -B build -G Ninja `
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe `
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe `
  -DCMAKE_PREFIX_PATH=C:/msys64/ucrt64 `
  -DASIO_INCLUDE_DIR=C:/msys64/ucrt64/include `
  -DCMAKE_BUILD_TYPE=Release `
  "-DFETCHCONTENT_SOURCE_DIR_CROW=$crow"
cmake --build build
ctest --test-dir build --output-on-failure
.\build\booktimer.exe
```

Use **Ctrl+C** in the server terminal to stop it. Run one server at a time on port 8080. To use a different loopback port or database, set `BOOKTIMER_PORT` or `BOOKTIMER_DB_PATH` in that PowerShell session before starting. Relative paths resolve from the starting directory. For example, `$env:BOOKTIMER_DB_PATH = 'build\review.sqlite3'` keeps a separate review database. Clear an override with `Remove-Item Env:BOOKTIMER_DB_PATH` or `Remove-Item Env:BOOKTIMER_PORT`.

| Local address | Expected result |
|---|---|
| `http://127.0.0.1:8080/` | Development landing page |
| `http://127.0.0.1:8080/api/health` | `200` with `{"data":{"status":"ok"}}` |
| `http://127.0.0.1:8080/api/ready` | `200` with `{"data":{"status":"ready"}}`, or `503` if the database is unavailable |

Use `curl.exe -i http://127.0.0.1:8080/api/ready` in a second terminal to see the HTTP headers and body. The server serves the landing page and three compiled shared assets. The frontend prototypes remain available through the local file paths documented above.

The default database is `data/booktimer.sqlite3`. Startup creates the parent directory and applies ordered SQL migrations inside an immediate transaction. SQLite records the schema version so a restart skips committed migrations. Each connection enables foreign keys and waits up to three seconds on SQLite locks. WAL mode lets readers see the last committed state while another connection is writing. Prepared statements bind values separately from SQL, and C++ objects close their SQLite handles and roll back uncommitted transactions when they go out of scope.

The C++ database checks and optional Python standard-library HTTP integration test use isolated databases under the CMake build directory. To maintain the existing browser regressions reproducibly, move their source into `tests/frontend/` in a dedicated follow-up, extract the shared Edge DevTools harness, and keep screenshots and browser profiles under ignored `frontend/build/`. Document the Python and Edge requirements alongside those tests.

### Decisions for the next backend slices

- Phase 6B should approve a pinned MSYS2 UCRT64 hashing dependency, hash parameters, and a secure local command to provision the initial Owner. [libsodium](https://doc.libsodium.org/password_hashing/default_phf) is the preferred option for Argon2id password hashes and [secure random bytes](https://doc.libsodium.org/generating_random_data) for sessions. The [standalone Argon2 reference package](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-argon2) is an alternative for hashing and needs a separate session-token entropy source. Define session lifetime, cookie and CSRF behavior, rate limits, account normalization, and revocation before implementing auth.
- The create-order API expects an idempotency key. The planning schema calls it optional. Decide the key's persistence, replay rules, and changed-quote response before the order service migration.
- The pickup API says “active statuses.” The project rules allow scheduling edits during Confirmed, Preparing, and Ready for pickup. Confirm date cutoffs and missed-collection behavior separately. The reporting, cover storage, staff invitation, and scheduler decisions above remain open for their own slices.
