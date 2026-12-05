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
