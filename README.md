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

Run these PowerShell commands from the repository root. For the current Phase 6B build, install the pinned libsodium package documented below before configuring. The configuration reuses the Crow `v1.3.5` checkout from Phase 0. Omit the `$crow` line and `-DFETCHCONTENT_SOURCE_DIR_CROW` argument if that checkout is absent. CMake then fetches the same tag from the official Crow repository.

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
| `http://127.0.0.1:8080/` | Redirect to sign-in or the current account's portal |
| `http://127.0.0.1:8080/api/health` | `200` with `{"data":{"status":"ok"}}` |
| `http://127.0.0.1:8080/api/ready` | `200` with `{"data":{"status":"ready"}}`, or `503` if the database is unavailable |

Use `curl.exe -i http://127.0.0.1:8080/api/ready` in a second terminal to see the HTTP headers and body. The server serves the [live Phase 7A pages](#phase-7a-live-authentication) and their compiled assets. Open the prototypes separately through the local file paths documented above.

The default database is `data/booktimer.sqlite3`. Startup creates the parent directory and applies ordered SQL migrations inside an immediate transaction. SQLite records the schema version so a restart skips committed migrations. Each connection enables foreign keys and waits up to three seconds on SQLite locks. WAL mode lets readers see the last committed state while another connection is writing. Prepared statements bind values separately from SQL, and C++ objects close their SQLite handles and roll back uncommitted transactions when they go out of scope.

The C++ database checks and optional Python standard-library HTTP integration test use isolated databases under the CMake build directory. The browser regression sources are in `tests/frontend/`. Their screenshots and temporary Edge profiles go under ignored `frontend/build/`.

### Decisions for the next backend slices

- The create-order API expects an idempotency key. The planning schema calls it optional. Decide the key's persistence, replay rules, and changed-quote response before the order service migration.
- The pickup API says “active statuses.” The project rules allow scheduling edits during Confirmed, Preparing, and Ready for pickup. Confirm date cutoffs and missed-collection behavior separately. The reporting, cover storage, staff invitation, and scheduler decisions above remain open for their own slices.

## Phase 6B authentication and accounts

The verified dependency is the MSYS2 UCRT64 package `mingw-w64-ucrt-x86_64-libsodium` version `1.0.22-3`. CMake checks for upstream libsodium `1.0.22` through the UCRT64 `pkg-config` on the PATH. With approval for the package installation, run the following in PowerShell. The command targets the single package from the existing MSYS2 package index. If the index advances, obtain the pinned build from the official MSYS2 archive and install the signed package with `pacman -U`. [MSYS2 libsodium package](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-libsodium)

```powershell
& C:/msys64/usr/bin/pacman.exe -S --needed --noconfirm mingw-w64-ucrt-x86_64-libsodium
& C:/msys64/usr/bin/pacman.exe -Q mingw-w64-ucrt-x86_64-libsodium
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
pkg-config --modversion libsodium
cmake -S . -B build
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

For a fresh build directory, use the full Phase 6A configure command above. The automatic migration adds appearance, session, and security audit storage while preserving prior records.

### Provision the first Owner

Verify which database you intend to provision. Use `data/booktimer.sqlite3` from the repository root, or set `BOOKTIMER_DB_PATH` for that terminal. To rehearse, use a new isolated path under `build/`.

```powershell
.\build\booktimer.exe provision-owner
.\build\booktimer.exe
```

Enter the Owner email and display name at the prompts. Enter and confirm the password in the two hidden prompts. The command requires a local interactive console and rejects a second initial Owner. The account and provisioning audit entry commit together. Use the same database path when starting the application.

### Verify an account over loopback

These PowerShell commands sign in to an existing account. For a rehearsal, use an Owner provisioned in an isolated database or a fictional Student registered through the [account API contract](docs/API_SPEC.md#phase-6b-account-api). The approved browser previews continue to use their own local sample flows.

```powershell
$base = 'http://127.0.0.1:8080'
$email = Read-Host 'Account email'
$secret = Read-Host 'Password' -AsSecureString
$credentials = [System.Net.NetworkCredential]::new('', $secret)
$loginBody = @{ email = $email; password = $credentials.Password } | ConvertTo-Json -Compress
$login = Invoke-RestMethod -Method Post -Uri "$base/api/auth/login" -Headers @{ Origin = $base } `
  -ContentType 'application/json' -Body $loginBody -SessionVariable booktimerSession
Remove-Variable loginBody, credentials, secret
$login.data.account
$me = Invoke-RestMethod -Uri "$base/api/auth/me" -WebSession $booktimerSession
$me.data.account
Invoke-RestMethod -Method Post -Uri "$base/api/auth/logout" -WebSession $booktimerSession `
  -Headers @{ Origin = $base; 'X-CSRF-Token' = $login.data.csrfToken }
Remove-Variable login, me, booktimerSession
```

The sample keeps the password and session details in temporary process memory. Inspect `data.account` to review account fields without printing the CSRF value.

### Security and lifecycle

- Argon2id encodes a randomly salted hash with 64 MiB, two iterations and one lane. The final Windows test averaged 159 ms to hash and 152 ms to verify across three samples each. `ctest --test-dir build -V -R authentication_security` repeats the benchmark. Successful login can refresh an older hash to the current parameters. [OWASP password storage guidance](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html)
- Only the digest of each 256-bit session bearer token is stored. The cookie is host-only, HttpOnly, and SameSite Strict. The Phase 6B executable accepts loopback HTTP only, with exact origin checks for writes and session-derived CSRF values for authenticated writes. A future HTTPS configuration must set `Secure` on its cookie and receive deployment review before public use.
- Sessions remain usable after restart until 24 hours from sign-in or 30 minutes since the last accepted protected request, whichever comes first. Logout revokes the current session. Password changes and account disablement or role changes revoke all relevant sessions. Expired and revoked rows are excluded from access and retained in this phase. Review a bounded purge/retention policy before live operation.
- `BOOKTIMER_LOGIN_ATTEMPTS` sets the process-wide login attempts per 60 seconds, default 20. Registration and password changes each have their own 10-per-minute limit. One HTTP password operation can run at a time. Restart resets these in-memory counters. Benchmark and select shared limits before running multiple instances.
- The JSON size limit is checked after Crow receives the request. Set an ingress body limit as part of any future public deployment design.
- Email verification, proof of school affiliation, verified recovery, and staff invitation delivery remain deployment or Phase 6F work. Provider and Owner feature access is enforced by the C++ route gates. Catalog, orders, and other application workflows continue in later phases.

### Browser regression sources

Run these from the repository root with Python and an installed Microsoft Edge. Set `BOOKTIMER_EDGE_BINARY` to the Edge executable if auto-discovery does not suit the machine.

```powershell
python tests/frontend/check_showcase.py
python tests/frontend/check_auth.py
python tests/frontend/check_student.py
python tests/frontend/check_management.py
```

## Phase 6C catalog and inventory

The application uses the Phase 6B schema and dependencies. To configure a fresh build directory, use the [full Phase 6A configure command](#phase-6a-application-server). To rebuild the existing configuration, run these commands from the repository root.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
cmake -S . -B build
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

The new `catalog_api` test starts BookTimer on a temporary loopback port with an isolated SQLite file. It verifies catalog behavior, concurrent management requests, rollback, audit rows and persistence across restart. The four browser suites above still exercise the approved previews.

### Rehearse with an isolated catalog

In the server PowerShell window, run the following from the repository root. The generated path creates a fresh review database under the ignored `build/` directory. Use a fictional Owner email and display name. Enter a test password at the hidden prompts. Use port 8081 when it is free.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
$env:BOOKTIMER_PORT = '8081'
$reviewName = 'catalog-review-' + [guid]::NewGuid().ToString('n') + '.sqlite3'
$env:BOOKTIMER_DB_PATH = Join-Path (Resolve-Path .\build).Path $reviewName
.\build\booktimer.exe provision-owner
if ($LASTEXITCODE -ne 0) { throw 'Review Owner provisioning failed.' }
.\build\booktimer.exe
```

In a second PowerShell window, run these requests. The commands print catalog results and keep the password and session values in process memory.

```powershell
$base = 'http://127.0.0.1:8081'
(Invoke-RestMethod "$base/api/ready").data.status
$email = Read-Host 'Fictional Owner email'
$secret = Read-Host 'Test password' -AsSecureString
$credentials = [System.Net.NetworkCredential]::new('', $secret)
$loginBody = @{ email = $email; password = $credentials.Password } | ConvertTo-Json -Compress
$login = Invoke-RestMethod -Method Post -Uri "$base/api/auth/login" -Headers @{ Origin = $base } `
  -ContentType 'application/json' -Body $loginBody -SessionVariable catalogSession
Remove-Variable loginBody, credentials, secret
$writeHeaders = @{ Origin = $base; 'X-CSRF-Token' = $login.data.csrfToken }
$books = "$base/api/provider/books"
$empty = Invoke-RestMethod "$base/api/books" -WebSession $catalogSession
$empty.pagination.total
$body = @{ title = 'Isolated Review Book'; author = 'Fictional Author'; priceCentavos = 35001; stockOnHand = 7 } |
  ConvertTo-Json -Compress
$created = Invoke-RestMethod -Method Post -Uri $books -WebSession $catalogSession `
  -Headers $writeHeaders -ContentType 'application/json' -Body $body
$id = $created.data.id
$created.data | Select-Object title, priceCentavos, stockOnHand, reservedStock, available
$adjust = @{ stockOnHand = 3; reason = 'Review recount' } | ConvertTo-Json -Compress
$updated = Invoke-RestMethod -Method Post -Uri "$books/$id/stock" -WebSession $catalogSession `
  -Headers $writeHeaders -ContentType 'application/json' -Body $adjust
$updated.data | Select-Object available, stockStatus
$detail = Invoke-RestMethod "$base/api/books/$id" -WebSession $catalogSession
$detail.data | Select-Object title, available, stockStatus
Invoke-RestMethod -Method Post -Uri "$base/api/auth/logout" -WebSession $catalogSession -Headers $writeHeaders
Remove-Variable login, writeHeaders, catalogSession
```

Expect `ready`, a total of `0`, creation at `35001` centavos with seven available and zero reserved, then three available with `low-stock` on both the adjustment and detail response. Press **Ctrl+C** in the server window to stop. Close that PowerShell window to clear its database and port overrides. The review database remains under `build/` if you want to reuse it for a restart check.

See the [catalog API contract](docs/API_SPEC.md#phase-6c-catalog-api) for date, filter, and archive commands. Cover upload remains deferred and the UI can use its approved placeholder. Before enabling uploads, approve a decoder and size limits. Options are a pinned, portable libpng build for PNG-only decode and re-encoding, or the native Windows PNG codec with a Windows-specific implementation and UCRT64 compatibility checks. [libpng manual](https://github.com/pnggroup/libpng/blob/libpng18/manuals/libpng-manual.txt) · [Windows PNG codec](https://learn.microsoft.com/en-us/windows/win32/wic/png-format-overview)

## Phase 6D study plans and scheduler

The existing MSYS2 compiler builds the scheduler using C++20 calendar types. Build with the commands in [Phase 6C](#phase-6c-catalog-and-inventory). The following command runs both Phase 6D suites.

```powershell
ctest --test-dir build --output-on-failure -R '^(scheduling_engine|study_plan_api)$'
```

[`scheduler::calculate`](backend/scheduler/schedule.cpp) takes the original deadline, confirmed extension days, required study days, an explicit reference date, available copies, an optional restock date and archive status. `Date` represents a calendar day with `std::chrono::sys_days`. The function adds the confirmed extension to the deadline, subtracts the study interval, and compares the latest buy date with the reference date. It returns the dates, signed slack, an action, a reason code, and warning flags. The HTTP server converts the current UTC clock to a Manila calendar date using the current UTC+08:00 offset, independent of the Windows timezone. The core accepts `0001-01-01` through `9999-12-31` for calendar values and results. The study-plan form and API use a narrower deadline range of 1900 through 2099. [IANA Asia/Manila timezone rules](https://data.iana.org/time-zones/tzdb/asia)

For example, March 15, 2027 plus two confirmed days gives March 17. Subtract five study days to get March 12 as the latest buy date. With a reference date of March 8, the result is four days of slack. If three copies are available, the action is `BUY_BY`. If zero copies are available and restock is estimated on March 12, the result is `WAIT_FOR_RESTOCK` with `RESTOCK_ESTIMATE`. [`tests/scheduler_test.cpp`](tests/scheduler_test.cpp) checks these boundaries and the remaining recommendation branches.

The C++ pickup evaluator distinguishes pending orders, reservations and completed orders. It flags the earliest current scheduled reservation as late only when its Manila date is after the latest buy date. A missing or past schedule leaves its reservation's pickup timing unknown. Phase 6E feeds it live order and pickup records and exposes each case in the study-plan response.

### Rehearse a study plan on loopback

Follow [the isolated catalog walkthrough](#rehearse-with-an-isolated-catalog) through adding the review book, adjusting it to three copies and signing out. Keep the review server running. Use the same second PowerShell window, where `$base` points to port 8081 and `$id` is the review book ID. Run the following and enter a fictional Student test password at the hidden prompt. Use a password of at least 15 characters.

```powershell
$reviewCode = [guid]::NewGuid().ToString('n')
$email = "plan-$reviewCode@example.test"
$secret = Read-Host 'Fictional Student password' -AsSecureString
$credentials = [System.Net.NetworkCredential]::new('', $secret)
$registration = @{ email = $email; password = $credentials.Password; studentId = "PLAN-$reviewCode";
  fullName = 'Fictional Student'; course = 'Example Program'; yearLevel = 'Year 1'; section = 'A' }
$null = Invoke-RestMethod -Method Post -Uri "$base/api/auth/register" -Headers @{ Origin = $base } `
  -ContentType 'application/json' -Body ($registration | ConvertTo-Json -Compress)
$loginBody = @{ email = $email; password = $credentials.Password } | ConvertTo-Json -Compress
$login = Invoke-RestMethod -Method Post -Uri "$base/api/auth/login" -Headers @{ Origin = $base } `
  -ContentType 'application/json' -Body $loginBody -SessionVariable planSession
Remove-Variable registration, loginBody, credentials, secret
$writeHeaders = @{ Origin = $base; 'X-CSRF-Token' = $login.data.csrfToken }
$plans = "$base/api/study-plans"
(Invoke-RestMethod $plans -WebSession $planSession).pagination.total
$deadline = [datetime]::UtcNow.AddHours(8).Date.AddDays(14).ToString('yyyy-MM-dd', [cultureinfo]::InvariantCulture)
$inputs = @{ bookId = [long]$id; deadlineDate = $deadline; studyDays = 5; confirmedExtensionDays = 2 }
$createdPlan = Invoke-RestMethod -Method Post -Uri $plans -WebSession $planSession -Headers $writeHeaders `
  -ContentType 'application/json' -Body ($inputs | ConvertTo-Json -Compress)
$planUrl = "$plans/$($createdPlan.data.id)"
(Invoke-RestMethod "$planUrl/recommendation" -WebSession $planSession).data |
  Select-Object originalDeadline, effectiveDeadline, referenceDate, latestBuy, slackDays, availableStock, action, warnings
```

Expect zero plans before creation, then `BUY_BY` with three available copies. If both requests use the same Manila date, expect 11 days of slack. The effective deadline is two days after the original deadline, and the latest buy date is five days before the effective deadline.

To check persistence, press **Ctrl+C** in the server window and run `./build/booktimer.exe` again in that same window so it uses the same review database and port. From the Student PowerShell window, read `$planUrl` again with `-WebSession $planSession`. Remove the plan with the authenticated DELETE request below, sign out, and stop the server with **Ctrl+C**.

```powershell
Invoke-RestMethod -Method Delete -Uri $planUrl -WebSession $planSession -Headers $writeHeaders
(Invoke-RestMethod $plans -WebSession $planSession).pagination.total
Invoke-RestMethod -Method Post -Uri "$base/api/auth/logout" -WebSession $planSession -Headers $writeHeaders
Remove-Variable login, writeHeaders, planSession
```

Expect zero plans after removal. The review book remains in the review catalog. See the [study-plan API contract](docs/API_SPEC.md#phase-6d-study-plan-api) for response fields and authorization rules.

## Phase 6E order, pickup and payment verification

Run the existing [configure and build steps](#phase-6c-catalog-and-inventory). The Phase 6E migration adds submission keys, payment records and pickup revisions. For a live database you intend to migrate later, take a SQLite backup before starting the new executable. The order integration suite uses temporary databases, starts its own loopback server, and includes a schema version 2 migration rehearsal.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure -R '^order_api$'
```

### Trace a three-title order

[`quote_order` and `submit_order`](backend/orders/orders.cpp) calculate the payable total and save the accepted prices as snapshots. In the integration test, the Student orders one Algebra at 35,001 centavos, two Biology at 1,251 each, and one Civics at 999. The server calculates 35,001 + 2,502 + 999 = **38,502 centavos**. The initial stock counts are 6, 4, and 4, with zero reservations. Submission leaves all those counts in place.

When a Provider confirms, [`transition_order` calls `apply_inventory`](backend/orders/orders.cpp) and checks each title inside the same immediate SQLite transaction. The reserved counts become 1, 2, and 1, with physical counts still 6, 4, and 4. Another writer waits for the transaction to finish and then sees the new availability. If a title runs short or an audit entry fails, rollback undoes every line of the confirmation.

After pickup assignment and readiness, the same transition function completes the order. Physical stock falls to 5, 2, and 3. The reservations return to zero, the payment row records 38,502 centavos, and the outstanding amount becomes zero. A stale completion request fails its expected-status check before stock can change again. [`assign_pickup` and `study_plan_fulfillment`](backend/orders/pickups.cpp) record schedule revisions and supply current timing to the study-plan recommendation.

### Rehearse checkout in an isolated review database

Use [the isolated catalog walkthrough](#rehearse-with-an-isolated-catalog) to start on port 8081 and create a fictional review book. Then run the first Student PowerShell block under [Rehearse a study plan on loopback](#rehearse-a-study-plan-on-loopback). Stop before the deletion and sign-out block so the Student session and review book ID stay available.

```powershell
$quoteBody = @{ items = @(@{ bookId = [long]$id; quantity = 1 }) } | ConvertTo-Json -Depth 4 -Compress
$quote = Invoke-RestMethod -Method Post -Uri "$base/api/orders/quote" -WebSession $planSession `
  -Headers $writeHeaders -ContentType 'application/json' -Body $quoteBody
$quote.data | Select-Object totalCentavos, paymentMethod
$line = $quote.data.items[0]
$checkout = @{ idempotencyKey = [guid]::NewGuid().ToString(); items = @(
  @{ bookId = $line.bookId; quantity = $line.quantity; expectedUnitPriceCentavos = $line.unitPriceCentavos }
) } | ConvertTo-Json -Depth 4 -Compress
$placed = Invoke-RestMethod -Method Post -Uri "$base/api/orders" -WebSession $planSession `
  -Headers $writeHeaders -ContentType 'application/json' -Body $checkout
$orderId = $placed.data.id
$placed.data | Select-Object orderRef, status, totalCentavos, amountPaidCentavos, amountDueCentavos
```

In a separate PowerShell window, sign the fictional Owner into the same loopback server using the [account verification login commands](#verify-an-account-over-loopback). Use port 8081, and run through login before the logout lines. Save the headers as `$staffHeaders = @{ Origin = $base; 'X-CSRF-Token' = $login.data.csrfToken }`. Enter the Student's review order ID when prompted.

```powershell
$orderId = Read-Host 'Isolated review order ID'
$management = "$base/api/provider/orders/$orderId"
$confirm = @{ expectedStatus = 'PENDING'; targetStatus = 'CONFIRMED' } | ConvertTo-Json -Compress
$confirmed = Invoke-RestMethod -Method Post -Uri "$management/transition" -WebSession $booktimerSession `
  -Headers $staffHeaders -ContentType 'application/json' -Body $confirm
$pickupTime = [datetime]::UtcNow.Date.AddDays(2).AddHours(4).ToString("yyyy-MM-dd'T'HH:mm:ss'Z'", [cultureinfo]::InvariantCulture)
$pickupBody = @{ scheduledAt = $pickupTime; location = 'Fictional review counter' } | ConvertTo-Json -Compress
$scheduled = Invoke-RestMethod -Method Put -Uri "$management/pickup" -WebSession $booktimerSession `
  -Headers $staffHeaders -ContentType 'application/json' -Body $pickupBody
$ready = @{ expectedStatus = 'CONFIRMED'; targetStatus = 'READY_FOR_PICKUP' } | ConvertTo-Json -Compress
$null = Invoke-RestMethod -Method Post -Uri "$management/transition" -WebSession $booktimerSession `
  -Headers $staffHeaders -ContentType 'application/json' -Body $ready
$collect = @{ expectedStatus = 'READY_FOR_PICKUP'; targetStatus = 'COMPLETED' } | ConvertTo-Json -Compress
$completed = Invoke-RestMethod -Method Post -Uri "$management/transition" -WebSession $booktimerSession `
  -Headers $staffHeaders -ContentType 'application/json' -Body $collect
$completed.data | Select-Object orderRef, status, totalCentavos, amountPaidCentavos, amountDueCentavos
```

Expect `PENDING` with the original quote due, then `COMPLETED` with that amount recorded as paid and zero due. The pickup response shows noon in Manila. Replay the original `$checkout` from the Student window to confirm the same order ID and current status. Sign out of both review sessions and press **Ctrl+C** in the server window. The review database is isolated under `build/`. See the [order and pickup API](docs/API_SPEC.md#phase-6e-order-and-pickup-api) for conflicts, other status transitions, and list filters.

## Phase 6F staff, notifications and reports

Build with the existing MSYS2 configuration and run the complete CTest suite, or run just the management integration tests. They use isolated SQLite files with fictional accounts, test a populated schema-v3 migration, and stop their loopback servers.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
cmake -S . -B build
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
ctest --test-dir build --output-on-failure -R '^management_api$'
```

### Review Provider activation locally

Start a new review database on port 8081 using the [isolated server walkthrough](#rehearse-with-an-isolated-catalog). Sign in as its fictional Owner using the [account login commands](#verify-an-account-over-loopback) with `$base = 'http://127.0.0.1:8081'`. Run through login and keep the session open. The following rehearsal holds the one-time secret in memory, passes it directly into the activation body, and prints only status and role.

```powershell
$ownerHeaders = @{ Origin = $base; 'X-CSRF-Token' = $login.data.csrfToken }
$providerEmail = 'review-' + [guid]::NewGuid().ToString('n') + '@example.test'
$inviteBody = @{ email = $providerEmail } | ConvertTo-Json -Compress
$issued = Invoke-RestMethod -Method Post -Uri "$base/api/owner/staff/invitations" `
  -WebSession $booktimerSession -Headers $ownerHeaders -ContentType 'application/json' -Body $inviteBody
$secretPassword = Read-Host 'Fictional Provider password (15 characters or more)' -AsSecureString
$providerCredentials = [System.Net.NetworkCredential]::new('', $secretPassword)
$activationBody = @{ email = $providerEmail; secret = $issued.data.secret; fullName = 'Fictional Provider';
  password = $providerCredentials.Password } | ConvertTo-Json -Compress
$activated = Invoke-RestMethod -Method Post -Uri "$base/api/auth/staff/activate" `
  -Headers @{ Origin = $base } -ContentType 'application/json' -Body $activationBody
Remove-Variable issued, activationBody, secretPassword, providerCredentials
$activated.data.account.role
(Invoke-RestMethod "$base/api/owner/staff/invitations?status=ACCEPTED" -WebSession $booktimerSession).data |
  Select-Object email, status, acceptedAt
(Invoke-RestMethod "$base/api/provider/reports" -WebSession $booktimerSession).data.period
```

Expect role `provider`, an `ACCEPTED` invitation and zero realized sales in a fresh review database. Sign in as the Provider separately to check the activation notice via `GET /api/notifications`. Use the Owner's audit list to see the issue and acceptance. The [Phase 6F API contract](docs/API_SPEC.md#phase-6f-management-services) includes the disable, restore, revoke, directory, report and notification endpoints. Sign out and stop the server with **Ctrl+C**. The review data is under `build/`.

Invitees enter the exact invited email and the secret in the activation body. Share one-time secrets privately. Keep them out of URLs, shell transcripts, shared messages and saved browser storage. The default invitation lifetime is 24 hours. To choose a different lifetime for a review, set `BOOKTIMER_INVITATION_HOURS` to an integer from 1 through 168 in the server's PowerShell window before starting it. This applies to newly issued invitations.

## Phase 7A live authentication

Use the existing MSYS2 and Ninja configuration. For a fresh build directory, use the [full configure command](#phase-6a-application-server). Run these commands from the repository root in a local PowerShell console. They provision a fictional Owner and start the server on port 8081 using a new review database under `build/`.

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
cmake --build build --parallel 2
$env:BOOKTIMER_DB_PATH = Join-Path (Resolve-Path .\build) ('auth-review-' + [guid]::NewGuid().ToString('n') + '.sqlite3')
$env:BOOKTIMER_PORT = '8081'
.\build\booktimer.exe provision-owner
.\build\booktimer.exe
```

1. Open `http://127.0.0.1:8081/` in a private browser window. Register a fictional Student and sign in. Reload `/student/` to check that the current session survives. Visit `/provider/` to check that it is denied.
2. Use **Sign out** in the profile menu. Reopen `/student/` to check that the server returns you to sign-in. Sign in with the fictional Owner from the console and check that `/provider/` opens.
3. For a Provider activation review, issue a fictional invitation through the existing [Owner invitation API](docs/API_SPEC.md#phase-6f-management-services). With the invited email and privately handed-off code, open `/activate` while signed out. Enter the code in the activation form and sign in after activation. The browser should open `/provider/`. Keep the code out of URLs and terminal output.
4. Review Light, Dark and System from the appearance controls. Close the private window and stop the server with **Ctrl+C**. The manual review database path is the value of `BOOKTIMER_DB_PATH` in that terminal.

For an isolated, repeatable review with automatic cleanup, stop any manual review server on port 8081 first. Python and Microsoft Edge run the real browser flow, including Owner provisioning and invitation handoff in memory. The optional screenshot flag saves blank forms in the ignored output directory. The browser test removes its temporary database and profile when it exits.

```powershell
python -B tests/frontend/check_live_auth.py .\build\booktimer.exe --screenshots frontend/build/live-auth
```

The portals show the signed-in account, appearance and sign-out controls. Account recovery remains deferred.

## Phase 7B live Student portal

The Student portal reads the signed-in profile, study plans, order history and catalog from the C++ server. The catalog starts empty in a fresh database. An authorized Owner or Provider can add review titles through the [catalog API](docs/API_SPEC.md#phase-6c-catalog-api). When checkout cannot confirm the result, reopen the cart and retry the pending submission in the same tab. It keeps the original request so the server can return the existing order if it already committed.

To verify the whole browser flow on an isolated database, build with the [Phase 7A steps](#phase-7a-live-authentication) and leave port 8081 free. The test creates fictional books through the management API, checks both sides of pickup assignment, restarts the server, and removes its temporary database and browser profile. The two optional screenshots go under the ignored build directory.

```powershell
python -B tests/frontend/check_live_student.py .\build\booktimer.exe --screenshots frontend/build/live-student
```

## Phase 7C live management portal

Use the [isolated startup commands](#phase-7a-live-authentication) for a local review. Sign in as the fictional Owner, then open **Profile settings** and **Staff & Access Management**. Issue a Provider invitation and hand the one-time code to the invited account privately. Open `/activate` in a separate browser profile. Enter the code there and sign in as that Provider. Use another browser profile for the Student account.

From **Inventory**, add a fictional book. In the Student profile, open the catalog, add a study plan, and submit an order. In the Provider profile, confirm the order, assign a Manila pickup, mark it ready, then record collection and payment. The Student can review pickup guidance and order history. The Provider can verify the final stock and realized sale in **Reports**.

Build first and leave port 8081 free for the automated review. It runs the Owner, Provider, and Student workflows in separate Edge profiles against one temporary database. It restarts the server and cleans up its temporary data. Screenshots go in the ignored build directory.

```powershell
python -B tests/frontend/check_live_management.py .\build\booktimer.exe --screenshots frontend/build/live-management
```

## Phase 7D account settings and notifications

Use the avatar menu in either portal to open **Account settings** or **Appearance**. Use the bell to review and mark notices as read. A changed password requires a fresh sign-in. Appearance and notice read states follow the signed-in account.

Build with the [Phase 7A instructions](#phase-7a-live-authentication) and leave port 8081 free. The Phase 7D browser test uses separate Edge profiles and an isolated database. It checks the real polling interval, restarts the server, and removes temporary accounts and records on exit.

```powershell
python -B tests/frontend/check_live_account.py .\build\booktimer.exe --screenshots frontend/build/live-account
```

## Phase 7E book covers

The build requires libpng 1.6.59. The approved Windows package is MSYS2 UCRT64 `mingw-w64-ucrt-x86_64-libpng` `1.6.59-2`, licensed under the PNG Reference Library License v2. It uses UCRT64 zlib. Windows distribution needs the libpng and zlib runtime DLLs and their license notices. Linux builds need compatible libpng development and runtime packages. [MSYS2 package](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-libpng?repo=ucrt64) · [libpng license](https://raw.githubusercontent.com/pnggroup/libpng/v1.6.59/LICENSE)

In **Inventory**, open **Add book** or **Edit book** and select a PNG cover. The editor previews the selection. Save the book to upload it, or select **Remove existing cover** and save. The approved placeholder appears when a cover is absent.

The server stores covers in `%LOCALAPPDATA%\BookTimer\covers` on Windows and the user data directory on Linux. To isolate a manual review, set `BOOKTIMER_COVER_DIR` to a fresh private directory alongside the temporary database before starting the server. Use a directory writable by BookTimer and inaccessible to other users and services. Back up the SQLite database and the cover directory together with the server stopped. If a crash interrupts cleanup, an unreferenced file can remain in that directory.

Build first and leave port 8081 free. Run regression suites and the live cover review from the repository root. The live review creates its own temporary database and cover directory, restarts the server, and saves screenshots under the ignored build directory.

```powershell
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
python -B tests/frontend/check_live_covers.py .\build\booktimer.exe --screenshots frontend/build/live-covers
```

## Phase 8B portable Windows x64 package

### Run the app

Extract the complete ZIP into a local folder you own. The Windows x64 package uses the system Universal CRT and opens your default browser at `http://127.0.0.1:8080/` after its own server is ready.

1. Double-click **Set Up Owner.cmd** to create the first Owner. The console prompts for an email address, display name, and a password confirmation. The password is hidden while typing. A package starts with an empty catalog and no accounts.
2. Double-click **Start BookTimer.cmd** and sign in. Keep its console open while using the app. If port 8080 is in use, stop the service holding it before starting BookTimer.
3. Press **Ctrl+C** in the BookTimer console to shut down gracefully. Use the same extracted folder next time.

The launcher resolves paths from its own folder and uses `data\booktimer.sqlite3` and `data\covers\`. Keep that folder private and writable. Use a separate extraction for each isolated review. Development environment overrides do not affect the portable launcher. A fresh package has empty data directories. Building another package creates a new output directory and leaves earlier copies intact. Backup, restoration, and upgrades are covered by the later Phase 8C work.

### Build and verify the ZIP

From the repository root, run the packaging script with PowerShell on the existing MSYS2 UCRT64 toolchain. It checks the reviewed package versions, builds in Release mode, and walks executable and DLL imports recursively. Both executables, only their required bundled DLLs, the startup scripts, and the notices go into the ZIP. HTML, CSS, JavaScript and database migrations are embedded in the main executable. The output includes a build manifest and a ZIP SHA-256.

```powershell
.\packaging\windows\Package-Windows.ps1
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
ctest --test-dir build/windows-release --output-on-failure
$zip = Get-ChildItem build/windows-dist -Recurse -Filter BookTimer-Windows-x64.zip |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
python -B tests/frontend/check_windows_package.py $zip.FullName
```

The build goes in `build\windows-release`. Each package is written under `build\windows-dist\<run>\`. Use `-Msys2Root` for a different installation location or `-CrowSource` for an existing clean Crow v1.3.5 checkout. Without a local checkout, the first configure fetches Crow. The package verification extracts into a space-and-Unicode path, replaces PATH for its child processes with Windows directories, and uses temporary database, cover, and browser profile directories. Add `--open-browser` to also exercise default-browser launch. This is an isolated same-machine check. An independent Windows system is still needed for clean-machine acceptance.

## Phase 8C maintenance and guides

The portable package includes **Maintenance.cmd** for creating, verifying, restoring, and recovering backups. Stop BookTimer first. Backups contain private data and stay outside Git.

- [Quick Start, Student and Management guide](docs/USER_GUIDE.md)
- [Maintenance, backup and upgrade guide](docs/MAINTENANCE.md)
- [Technical architecture and academic defense guide](docs/TECHNICAL_GUIDE.md)

After rebuilding the ZIP with the Phase 8B packaging command, pass it to the isolated maintenance check. This test uses temporary Unicode-path installations and Windows-only PATH.

```powershell
python -B tests/frontend/check_windows_maintenance.py $zip.FullName
```
