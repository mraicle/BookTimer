# BookTimer Console Edition

**After Hours** · Every page counts.

Phase C1 is an interactive terminal prototype with one fictional Student view and one Provider view. Both use the same session data and a fixed reference date of **December 10, 2026**. Restarting restores the sample books and orders.

## Build and run

From the repository root, use PowerShell with the existing MSYS2 UCRT64 toolchain on your path.

```powershell
cmake -S console -B console/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build console/build --parallel 6
ctest --test-dir console/build --output-on-failure
.\console\build\booktimer-console.exe
```

The build uses C++20, GCC 16.2.0, CMake 4.5.1, and Ninja 1.13.2 in the verified Windows environment. CMake FetchContent retrieves [FTXUI v7.0.3](https://github.com/ArthurSonzogni/FTXUI/releases/tag/v7.0.3) at commit `f921fad208912747c17d129a8ef75ec7624b6eec`. FTXUI is the only third-party application library. The first configure needs Git and access to the FTXUI repository. The executable runs offline.

The Windows build applies a small patch to the pinned dependency to handle native console mouse records. FTXUI still owns the terminal event loop and terminal setup and restoration. Use Windows Terminal with TrueColor for the intended palette. FTXUI honors the `NO_COLOR` environment variable.

## Screens and controls

| Area | What you can do |
| --- | --- |
| Role selection and Settings | Skip the opening with Enter, Space, Esc, or the on-screen button. Enter either portal, set reduced motion or ASCII symbols, or exit. |
| Student Home | See active plans, order count, and the next adjusted deadline. Open the planner from the desk shortcut. |
| Study Planner | Search and choose a book, type a deadline or pick it on the calendar, adjust study days and confirmed extension days, read the live recommendation, and save or reset the form. |
| Books and Student Orders | Search books, scroll the catalog, inspect prices and availability, change quantity, place an order, or start a plan. Filter order history and review pickup details. Cancel eligible orders through a dialog. |
| Provider Overview and Inventory | Review pending orders, available copies, and pickups. Search stock, adjust copies on hand, or add a fictional title. |
| Provider Orders and Pickups | Filter the queue, confirm or reject requests, schedule a pickup, mark it ready, then complete it. Confirmation reserves copies and completion removes them from stock. |

Tab and Shift+Tab cycle through controls. Enter activates the focused control. Use arrow keys through menus, list rows, and calendar days. Esc dismisses a dialog or returns to the role menu. Click controls with the mouse and scroll lists with the wheel, arrow keys, or the on-screen scroll controls. Use Page Up and Page Down to scroll the page in compact layouts. In a text field, use Ctrl+U to clear it and Home or End to move the caret.

Launch with `--reduced-motion` to also skip the opening. Use `--ascii` for ASCII artwork and decorative symbols. Settings apply until exit. Layouts stack below 86 terminal columns and show resize guidance below 43 columns or 16 rows.

In full motion, the opening fades in the wordmark and sweeps an accent bar across it. Role choices enter in sequence. Mouse hover interpolates foreground and background colors, and navigation indicators slide as focus or the active tab changes. Page entrances use a character-cell wipe. The planner animates its slack meter and day count, and the home and overview counters roll to their current values. Dialogs slide in, and success feedback has a brief animated marker.

## C1.1 interactive artwork

Hover over a star in the role selection or Student Home artwork to make it brighten. Click the window to send a shooting star across the panes. On Student Home, hover over the plant to increase its sway or click it to make it bounce. The effects ease back into independently timed twinkles and gentle leaf motion. These gestures leave keyboard focus on the current control. Reduced motion keeps the scene still, and ASCII mode uses characters for the same gestures.

## Review walkthrough

1. Open Student → Study Planner. With a deadline of `2026-12-22`, seven study days, and zero extension days, **The Geometry of Rain** gives **BUY BY Dec 15**. Change the deadline to `2026-12-17` for **BUY NOW**. Restore December 22 and choose **Notes from the Lantern Lab** for **WAIT FOR RESTOCK** or **A Field Guide to Small Ideas** for **USE AN ALTERNATIVE**.
2. In Books, find **The Geometry of Rain**, set the quantity, and place an order. Return to the role menu and open Provider → Orders. Confirm the new request, open the pickup form, save a location and time, mark the order ready, and complete it. Back in Student → Orders, verify the status and pickup record.
3. In Provider → Inventory, add a book with a title, author, peso price, and opening stock. Find it through the Student catalog. Try a narrow window, then change the motion and symbol settings.

## Source layout

| File | Responsibility |
| --- | --- |
| `src/main.cpp` | Reads command-line flags and starts the FTXUI app. |
| `src/state.*` | Holds the demo records in vectors, validates edits, and checks the allowed order status changes. |
| `src/schedule.*` | Uses standard calendar dates and day arithmetic. The three calculations are adjusted deadline, latest buying date, and slack. The recommendation also checks stock and the estimated restock date. These files compile without FTXUI. |
| `src/ui.*` | Builds shared controls and navigation. It uses each control's rendered cell rectangle for mouse hit tests and keeps keyboard focus visible while scrolling. |
| `src/animation.*` | Tracks time-based easing with `std::chrono::steady_clock`. Short animations request frames while active. A stoppable worker posts occasional redraw events for the ambient artwork. |
| `src/artwork.*` | Draws the existing Canvas scenes and their mouse effects. Mouse hit tests use the artwork's position and the visible portion after clipping. |
| `src/student.cpp`, `src/provider.cpp` | Build each role's screens and connect controls to the shared state. |
| `tests/model_test.cpp` | Checks scheduling boundaries, price arithmetic, reservations, cancellation, and pickup completion without a terminal. |

## Terminal captures

These images were rendered from ANSI output captured while running the actual executable in a Windows pseudoconsole. They show the app's terminal cells without Windows Terminal window chrome.

- [Opening](screenshots/startup.png) and [role selection](screenshots/roles.png)
- [Student home](screenshots/student-home.png), [study planner](screenshots/study-planner.png), and [calendar](screenshots/planner-calendar.png)
- [Catalog](screenshots/catalog.png), [Provider inventory](screenshots/provider-inventory.png), and [pickups](screenshots/provider-pickups.png)
- [Compact layout](screenshots/compact.png)

## Verification

- The Windows Release build and `ctest --test-dir console/build --output-on-failure` passed. The model test covers all four recommendations, date boundaries, maximum order totals, stock reservations, cancellation, and pickup completion.
- The automated Windows pseudoconsole run fed keyboard events and native Windows mouse records to the executable. It verified the opening and exit, forward and reverse focus, hover, clicks, wheel scrolling, planner inputs and calendar, inventory validation, the order and pickup workflow, and appearance settings.
- The local review harness ran with `python console/build/verify-c1.py`. It used a mouse-record helper built with `g++ -std=c++20 console/build/conpty-mouse.cpp -o console/build/conpty-mouse.exe`. Its files are under the ignored build directory.
- The resize path changed the same running session from 118×31 to 60×22, 43×16, and 36×12, then back to 118×31. The test checked mouse navigation after resizing and the small-window guidance. It also checked that the reduced-motion role screen produced no idle output during a short sample.
- The captures were reviewed visually. A manual Windows Terminal session, including its physical mouse behavior and any emulator-specific flicker, remains for owner review.
- The C1.1 review ran `python console/build/verify-c1-1.py` with the same pseudoconsole helper. It sampled terminal frames for twinkle timing, stronger hover sway, bounce and settle, brightening and fade, and shooting-star travel. It exercised mouse hit regions after scrolling at 60×22, while clipped at 43×16, and after restoring 118×31. It also checked keyboard focus, ASCII gestures, a static reduced-motion scene, and clean exit.

## C1 limits

The prototype uses a single fictional student, one book per order, and session-only records and settings. The simplified order workflow goes from confirmed to ready after pickup scheduling. Price, stock, pickup time, and the demo reference date are intentionally bounded for the prototype. Keyboard entry supports editing text and scrolling it horizontally. The catalog searches ASCII case-insensitively.

Suggested C1.1 Git message is `Add interactive After Hours artwork`.
