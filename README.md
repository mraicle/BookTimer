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

The adapter uses December 5, 2026 as its fixed Manila preview date. It warns when any scheduled active order for a plan's title has a pickup date after the latest buy date. A cart rejects quantities above currently available copies, while a submitted sample order reserves no stock. Rejected orders appear in **All orders**. Email and student ID are read-only in the sample profile. These are review assumptions for later API integration.
