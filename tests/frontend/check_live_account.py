"""Exercise Phase 7D with independent browser sessions and a temporary database."""

import argparse
import json
from pathlib import Path
from secrets import token_hex
from tempfile import TemporaryDirectory
from time import monotonic, sleep

from check_live_auth import PORT, bearer_cookie, browser_page, fill, open_form, provision_owner, request, server, sign_in, verify_port_free, wait_for_path
from check_live_management import check_activation, management_go, move, session
from check_live_student import action, close_dialog, edit_plan, enroll, go, see
from catalog_api_test import CatalogTest
from order_api_test import day_in_manila, pickup_at, schedule


def wait(page, expression, seconds=22):
    deadline = monotonic() + seconds
    while monotonic() < deadline:
        if page.js(expression):
            return
        sleep(.15)
    raise AssertionError(f"Timed out: {expression}. {page.state()}")


def settings(page):
    page.call("Page.bringToFront")
    page.click(".avatar")
    page.click('[data-dialog-open="account-settings-dialog"]')
    see(page, '[data-settings="profile"]')
    see(page, '[data-settings="preferences"]')


def save(page, which, message):
    page.click(f'[data-settings="{which}"] button[type="submit"]')
    see(page, f'[data-settings="{which}"] [role="status"]', message)


def close_settings(page):
    page.key("Escape", 27)
    page.wait('!document.getElementById("account-settings-dialog").open')


def update_name(page, name, student=False):
    settings(page)
    assert page.js('document.getElementById("settings-email").readOnly')
    assert page.js('Boolean(document.getElementById("settings-course"))') == student
    if student:
        assert page.js('document.getElementById("settings-studentId").readOnly')
        fill(page, "settings-course", "Fictional Research Program")
    fill(page, "settings-fullName", name)
    save(page, "profile", "Profile saved.")
    close_settings(page)


def preference(page, key, enabled):
    settings(page)
    selector = f'input[name="{key}"]'
    if page.js(f'document.querySelector({json.dumps(selector)}).checked') != enabled:
        page.click(selector)
    save(page, "preferences", "Notification preferences saved.")
    close_settings(page)


def count(page, expected):
    label = f"Notifications, {expected} unread" if expected else "Notifications"
    wait(page, f'document.getElementById("notification-trigger")?.getAttribute("aria-label") === {json.dumps(label)}')


def notice(page, title):
    wait(page, f'[...document.querySelectorAll(".notification-list li strong")].some(row => row.textContent === {json.dumps(title)})')


def open_notifications(page):
    page.call("Page.bringToFront")
    page.click("#notification-trigger")
    page.wait('document.getElementById("notification-trigger").getAttribute("aria-expanded") === "true"')


def watch(page):
    page.js('''(() => {
        window.testTraffic = [];
        const send = window.fetch;
        window.fetch = async (url, options) => {
            const path = new URL(url).pathname;
            const start = performance.now();
            try {
                if (window.testOffline && path.startsWith("/api/notifications")) throw new TypeError("Isolated network failure");
                const result = await send(url, options);
                window.testTraffic.push({path, start, elapsed:performance.now() - start, status:result.status});
                return result;
            } catch (error) {
                window.testTraffic.push({path, start, elapsed:performance.now() - start, status:0});
                throw error;
            }
        };
    })()''')


def polling_and_notifications(page, provider, test, owner, staff, student, pictures):
    buy = test.add(owner, {"title": "Fictional Astronomy", "author": "Example Author", "priceCentavos": 35001, "stockOnHand": 7})[0]["data"]["id"]
    restock = test.add(owner, {"title": "Fictional Cartography", "author": "Example Author", "priceCentavos": 2399, "stockOnHand": 0})[0]["data"]["id"]
    go(page, "plans")
    edit_plan(page, buy, 8, 2)
    edit_plan(page, restock, 8, 2)
    see(page, '[data-recommendation="USE_ALTERNATIVE"]', "Fictional Cartography")
    management_go(provider, "inventory")
    see(provider, ".inventory-list", "Fictional Cartography")
    settings(page)
    fill(page, "settings-fullName", "Unsaved draft")
    watch(page)
    test.call(f"/api/provider/books/{restock}/stock", 200, "POST", {"stockOnHand": 5, "reason": "Isolated restock"}, owner)
    count(page, 1)
    wait(provider, '[...document.querySelectorAll(".inventory-list li")].some(row => row.textContent.includes("Fictional Cartography") && row.textContent.includes("Available5"))')
    assert page.js('document.getElementById("settings-fullName").value === "Unsaved draft" && document.getElementById("account-settings-dialog").open')
    close_settings(page)
    wait(page, '[...document.querySelectorAll("[data-recommendation=BUY_BY] h2")].some(node => node.textContent === "Fictional Cartography")')
    go(page, "catalog")
    action(page, "add-book", buy)
    see(page, "#cart-count", "1")
    go(page, "cart")
    action(page, "checkout")
    see(page, "#student-dialog-body", "350.01")
    test.call(f"/api/provider/books/{buy}", 200, "PATCH", {"priceCentavos": 35002}, owner)
    previous = page.js('window.testTraffic.filter(row => row.path === "/api/notifications/unread-count").length')
    wait(page, f'window.testTraffic.filter(row => row.path === "/api/notifications/unread-count").length > {previous}')
    assert page.js('document.getElementById("student-dialog").open && document.getElementById("student-dialog-body").textContent.includes("350.01")')
    action(page, "place-order")
    see(page, '[data-action="place-order"]', "Accept updated prices")
    action(page, "place-order")
    see(page, "#student-dialog-body", "Awaiting payment at pickup")
    close_dialog(page)
    order = test.call("/api/orders", session=student)[0]["data"][0]["id"]

    management_go(provider, "orders")
    action(provider, "order", order)
    move(provider, order, "CONFIRMED", "Confirmed")
    go(page, "plans")
    count(page, 2)
    day = day_in_manila(3)
    schedule(test, staff, order, pickup_at(day), "Fictional notification counter")
    schedule(test, staff, order, pickup_at(day), "Fictional notification counter")
    schedule(test, staff, order, pickup_at(day), "Fictional revised counter")
    count(page, 4)
    wait(page, 'document.querySelector("#student-view").textContent.includes("Timely pickup scheduled")')
    open_notifications(page)
    for title in ("Order confirmed", "Pickup scheduled", "Pickup rescheduled", "Planned book available"):
        notice(page, title)
    page.click('[data-notice="read"]')
    count(page, 3)
    page.click('[data-notice="all"]')
    count(page, 0)
    notice(page, "Order confirmed")
    assert not page.js('Boolean(document.querySelector(".notification-list .badge"))')
    page.width(320)
    assert page.js('''(() => {
        const panel = document.getElementById("notifications");
        const bounds = panel.getBoundingClientRect();
        return bounds.width > 0 && bounds.left >= 0 && bounds.right <= document.documentElement.clientWidth &&
            panel.scrollWidth === panel.clientWidth;
    })()'''), "Notifications must fit at 320 px"
    if pictures:
        page.width(375)
        page.screenshot(pictures / "notifications-mobile.png")
    page.width(1440)
    page.click('[data-notice="order"]')
    see(page, "#student-dialog-body", "Fictional revised counter")
    close_dialog(page)

    preference(page, "restockAlerts", False)
    for stock in (0, 5):
        test.call(f"/api/provider/books/{restock}/stock", 200, "POST", {"stockOnHand": stock, "reason": "Isolated preference test"}, owner)
    assert test.call("/api/notifications/unread-count", session=student)[0]["data"]["unreadCount"] == 0
    assert all(row["type"] not in ("LOW_STOCK", "OUT_OF_STOCK") for row in test.call("/api/notifications", session=staff)[0]["data"])
    assert any(row["type"] == "ORDER_SUBMITTED" for row in test.call("/api/notifications", session=staff)[0]["data"])

    # Nine distinct revisions fill the next page. Repeating the last schedule must not add an entry.
    for index in range(9):
        schedule(test, staff, order, pickup_at(day), f"Fictional revision {index + 1}")
    schedule(test, staff, order, pickup_at(day), "Fictional revision 9")
    count(page, 9)
    open_notifications(page)
    see(page, '[data-notice="page"][data-id="2"]')
    page.click('[data-notice="page"][data-id="2"]')
    notice(page, "Order confirmed")
    assert page.js('document.querySelectorAll(".notification-list li").length') == 3
    see(page, 'nav[aria-label="Notification pages"]', "Page 2 of 2")
    page.click('[data-notice="all"]')
    count(page, 0)
    page.key("Escape", 27)
    activity = page.js('window.testTraffic')
    reads = [row for row in activity if row["path"] == "/api/notifications/unread-count" and row["status"] == 200]
    gaps = [round((right["start"] - left["start"]) / 1000, 1) for left, right in zip(reads, reads[1:])]
    assert any(14.5 <= gap <= 19 for gap in gaps), gaps
    print(f"Polling sample: {len(activity)} API calls, {len(reads)} unread reads, max successful unread latency {max(row['elapsed'] for row in reads):.0f} ms; observed 15-second cadence.", flush=True)

    page.js('Object.defineProperty(document, "hidden", { configurable:true, value:true }); document.dispatchEvent(new Event("visibilitychange"))')
    sleep(.5)
    hidden_start = page.js('window.testTraffic.length')
    sleep(15.5)
    assert page.js('window.testTraffic.length') == hidden_start
    page.js('delete document.hidden; document.dispatchEvent(new Event("visibilitychange"))')
    wait(page, f'window.testTraffic.length > {hidden_start}', seconds=5)

    page.js('window.testOffline = true; window.dispatchEvent(new Event("focus"))')
    wait(page, 'window.testTraffic.some(row => row.status === 0)')
    failed = page.js('window.testTraffic.filter(row => row.status === 0).length')
    page.js('window.dispatchEvent(new Event("focus")); document.dispatchEvent(new Event("visibilitychange"))')
    sleep(2)
    assert page.js('window.testTraffic.filter(row => row.status === 0).length') == failed
    page.js('window.testOffline = false')
    print("Cross-portal updates, protected drafts and checkout, notice pagination and read actions, preferences, and backoff passed.", flush=True)
    return order


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("--screenshots", type=Path)
    args = parser.parse_args()
    verify_port_free()
    if args.screenshots:
        args.screenshots.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="live-account-", dir=Path.cwd() / "build") as temporary:
        root = Path(temporary)
        database = root / "isolated.sqlite3"
        owner_email, owner_password = "account-review-owner@example.test", token_hex(20)
        provision_owner(args.executable, database, owner_email, owner_password)
        test = CatalogTest(PORT, database)
        with browser_page(root / "owner") as owner, browser_page(root / "provider") as provider, browser_page(root / "student") as page:
            with server(database, PORT, root):
                for browser in (owner, provider, page):
                    browser.width(1440)
                open_form(owner, "/login")
                sign_in(owner, owner_email, owner_password, "/provider/")
                owner_session = session(owner)
                _, _, staff = check_activation(owner, provider, test, owner_session, token_hex(20))
                password = token_hex(20)
                student, student_id = enroll(page, password)
                update_name(owner, "Fictional Settings Owner")
                update_name(provider, "Fictional Settings Provider")
                update_name(page, "Fictional Settings Student", student=True)
                test.call("/api/profile", 422, "PATCH", {"course": "Restricted"}, staff)
                test.call("/api/profile", 422, "PATCH", {"email": "restricted@example.test"}, student)
                test.call("/api/profile", 422, "PATCH", {"studentId": "RESTRICTED"}, student)
                preference(provider, "inventoryAlerts", False)
                preference(page, "restockAlerts", True)
                page.click(".avatar")
                page.click('[data-dialog-open="appearance-dialog"]')
                page.click('#student-theme input[value="system"]')
                page.wait('!document.getElementById("student-theme").disabled && BookTimerTheme.preference === "system"')
                page.media("dark", "reduce")
                assert page.js('document.documentElement.dataset.theme === "dark"')
                page.key("Escape", 27)
                settings(page)
                if args.screenshots:
                    page.screenshot(args.screenshots / "account-settings-desktop.png")
                page.width(320)
                assert page.js('''(() => {
                    const dialog = document.getElementById("account-settings-dialog");
                    const bounds = dialog.getBoundingClientRect();
                    return bounds.left >= 0 && bounds.right <= innerWidth && dialog.scrollWidth === dialog.clientWidth;
                })()'''), "Account settings must fit at 320 px"
                close_settings(page)
                page.width(1440)
                order = polling_and_notifications(page, provider, test, owner_session, staff, student, args.screenshots)
                notices = test.call("/api/notifications", session=student)[0]["data"]
                test.call(f'/api/notifications/{notices[0]["id"]}/read', 404, "POST", session=staff)
                foreign = request(PORT, "/api/notifications", headers={"Cookie": staff[0], "X-BookTimer-Account": str(student_id)})
                assert foreign[0] == 409 and b"ACCOUNT_CHANGED" in foreign[2]
            verify_port_free()
            with server(database, PORT, root):
                page.call("Page.reload")
                see(page, "#student-menu-name", "Fictional Settings Student")
                assert owner.js('BookTimerApi.session().then(data => data.account.fullName)') == "Fictional Settings Owner"
                assert provider.js('BookTimerApi.session().then(data => data.account.fullName)') == "Fictional Settings Provider"
                assert page.js('BookTimerTheme.preference === "system"')
                page.click("#notification-trigger")
                notice(page, "Pickup rescheduled")
                count(page, 0)
                page.key("Escape", 27)

                old = bearer_cookie(page)
                other_headers = test.call("/api/auth/login", 200, "POST", {"email": "student-browser@example.test", "password": password})[1]
                second_cookie = other_headers["Set-Cookie"].split(";", 1)[0]
                settings(page)
                replacement = token_hex(20)
                for field, value in (("currentPassword", password), ("newPassword", replacement), ("confirmPassword", "mismatch")):
                    fill(page, "settings-" + field, value)
                save(page, "password", "same new password")
                for field, value in (("currentPassword", password), ("newPassword", replacement), ("confirmPassword", replacement)):
                    fill(page, "settings-" + field, value)
                page.click('[data-settings="password"] button[type="submit"]')
                wait_for_path(page, "/login")
                for cookie in (old, second_cookie):
                    assert request(PORT, "/api/auth/me", headers={"Cookie": cookie})[0] == 401
                sign_in(page, "student-browser@example.test", replacement, "/student/")
                assert page.js('BookTimerTheme.preference === "system"')
                count(page, 1)
                page.click("#notification-trigger")
                notice(page, "Password changed")
                page.key("Escape", 27)
                assert test.call(f"/api/orders/{order}", session=session(page))[0]["data"]["id"] == order
                go(page, "catalog")
                see(page, ".book-grid")
                action(page, "add-book")
                see(page, "#cart-count", "1")
                credentials = json.dumps({"email": owner_email, "password": owner_password})
                switch = page.js('fetch("/api/auth/login", {method:"POST",headers:{"Content-Type":"application/json"},'
                                 f'body:JSON.stringify({credentials})' + '}).then(response => response.status)')
                assert switch == 200
                page.js('void BookTimerApi.request("/api/notifications").catch(() => {})')
                wait_for_path(page, "/provider/")
                see(page, "#account-name", "Fictional Settings Owner")
                assert page.js('BookTimerTheme.preference === "light" && !Object.keys(sessionStorage).some(key => key.startsWith("booktimer.student.cart."))')
                assert not page.js('document.getElementById("profile-menu").textContent.includes("Fictional Settings Student")')
                failures = []
                for role, browser in (("Owner", owner), ("Provider", provider), ("Student", page)):
                    for event in browser.exceptions:
                        details = event["exceptionDetails"]
                        failures.append((role, details.get("url", ""), details.get("lineNumber"),
                            details.get("exception", {}).get("description", details["text"]).splitlines()[0]))
                assert not failures, failures
    assert not root.exists()
    verify_port_free()
    print("Profile, explicit sign-in after password rotation, session revocation, restart, and account isolation passed.", flush=True)


if __name__ == "__main__":
    main()
