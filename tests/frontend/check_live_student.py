"""Exercise the signed-in Student portal in Edge on its isolated loopback server."""

import argparse
import json
from pathlib import Path
from secrets import token_hex
from tempfile import TemporaryDirectory
from time import time

from check_live_auth import (
    HTML, PORT, bearer_cookie, browser_page, fill, navigate, open_form, provision_owner,
    request, screenshot, server, sign_in, submission_result, verify_port_free, wait_for_path,
)
from catalog_api_test import CatalogTest
from order_api_test import day_in_manila, detail, pickup_at, schedule, transition


def see(page, selector, text=None):
    element = f"document.querySelector({json.dumps(selector)})"
    match = "" if text is None else f".textContent.includes({json.dumps(text)})"
    page.wait(f"Boolean({element}{'?' if match else ''}{match})")


def go(page, fragment):
    page.js(f"location.hash = {json.dumps(fragment)}")
    label = {"overview": "Overview", "catalog": "Book catalog", "plans": "Study plans", "orders": "My orders",
             "cart": "Cart", "profile": "Student profile"}[fragment]
    page.wait(f"location.hash === {json.dumps('#' + fragment)} && !document.getElementById('student-view').hidden && "
              f"document.getElementById('current-view').textContent === {json.dumps(label)}")


def choose(page, field, value):
    page.js(f'''(() => {{
        const input = document.getElementById({json.dumps(field)});
        input.value = {json.dumps(value)};
        input.dispatchEvent(new Event(input.type === 'search' ? 'input' : 'change', {{bubbles:true}}));
    }})()''')


def action(page, name, record=None):
    selector = f'[data-action="{name}"]'
    if record is not None:
        selector += f'[data-id="{record}"]'
    selector += ':not(dialog:not([open]) *):not([aria-disabled="true"]):not(:disabled)'
    see(page, selector)
    page.click(selector)


def close_dialog(page):
    page.key("Escape", 27)
    page.wait('!document.getElementById("student-dialog").open')


def login(test, email, password):
    result, headers = test.call("/api/auth/login", 200, "POST", {"email": email, "password": password})
    return headers["Set-Cookie"].split(";", 1)[0], result["data"]["csrfToken"]


def enroll(page, password):
    email = "student-browser@example.test"
    open_form(page, "/register")
    for field, value in {"full-name": "Fictional Learner", "student-id": "LIVE-STUDENT", "email": email,
                         "course": "Example Program", "year-level": "Year 2", "section": "A",
                         "password": password, "confirm-password": password}.items():
        fill(page, field, value)
    page.click(".submit-button")
    submission_result(page, "success")
    page.click("#auth-status + a")
    wait_for_path(page, "/login")
    sign_in(page, email, password, "/student/")
    account_id = page.js('BookTimerApi.session().then(data => data.account.id)')
    csrf = page.js('BookTimerApi.session().then(data => data.csrfToken)')
    assert not page.js('Boolean(document.querySelector(".preview-strip, #scenario-dialog"))')
    assert request(PORT, "/assets/student-preview.js")[0] == 404
    return (bearer_cookie(page), csrf), account_id


def seed_catalog(test, owner):
    data = {"author": "Fictional Author", "course": "Example Program", "subject": "Lunar Studies"}
    books = {}
    for label, title, price, stock in (
        ("by", "A Guide to Orbits", 35001, 4), ("now", "B Guide to Calculus", 1250, 7),
        ("restock", "C Guide to Optics", 2500, 0), ("alternative", "D Guide to Astronomy", 500, 0),
    ):
        fields = {**data, "title": title, "priceCentavos": price, "stockOnHand": stock}
        if label == "restock":
            fields["restockDate"] = day_in_manila(2).isoformat()
        books[label] = test.add(owner, fields)[0]["data"]["id"]
    for index in range(18):
        fields = {**data, "title": f"Reference {index + 1:02d}", "priceCentavos": 700 + index,
                  "stockOnHand": 100, "subject": "Reference", "course": "Other Program"}
        books[f"reference{index}"] = test.add(owner, fields)[0]["data"]["id"]
    return books


def check_catalog(page, test, owner, student, books, pictures):
    action(page, "retry-catalog")
    see(page, ".results-count", "22 titles")
    assert page.js('document.querySelectorAll(".book-grid article").length') == 20
    action(page, "catalog-page", 2)
    see(page, ".student-pagination", "Page 2 of 2")
    assert page.js('document.querySelectorAll(".book-grid article").length') == 2
    choose(page, "book-search", "Lunar Studies")
    see(page, ".results-count", "4 titles")
    choose(page, "book-course", "Other Program")
    see(page, "#catalog-results", "No matching books")
    choose(page, "book-course", "example program")
    see(page, ".results-count", "4 titles")
    choose(page, "availability", "out-of-stock")
    see(page, ".results-count", "2 titles")
    choose(page, "book-sort", "price-desc")
    see(page, ".book-grid article:first-child h2", "C Guide to Optics")
    choose(page, "availability", "all")
    see(page, ".results-count", "4 titles")
    action(page, "book-details", books["by"])
    see(page, "#student-dialog-body", "350.01")
    see(page, "#student-dialog-body", "Lunar Studies")
    close_dialog(page)
    spare = books["reference17"]
    test.call(f"/api/provider/books/{spare}/archive", 200, "POST", {"reason": "Isolated archived listing test"}, owner)
    test.call(f"/api/books/{spare}", 404, session=student)
    choose(page, "book-search", "Reference 18")
    see(page, "#catalog-results", "No matching books")
    action(page, "clear-filters")
    see(page, ".results-count", "21 titles")
    if pictures:
        page.screenshot(pictures / "student-catalog-desktop.png")
    print("Empty/error recovery, book details, search, filters, sort, paging and archive restrictions passed", flush=True)


def edit_plan(page, book_id, deadline_days, study_days, extension=0, plan_id=None):
    action(page, "edit-plan" if plan_id else "new-plan", plan_id)
    see(page, "#plan-deadline")
    if not plan_id:
        choose(page, "plan-book", str(book_id))
    choose(page, "plan-deadline", day_in_manila(deadline_days).isoformat())
    choose(page, "plan-study", str(study_days))
    choose(page, "plan-extension", str(extension))
    if extension:
        fill(page, "plan-note", "Confirmed by the fictional class instructor")
    page.click('[data-form="plan"] [type="submit"]')
    page.wait('!document.getElementById("student-dialog").open && Boolean(document.querySelector(".plan-card"))')


def check_plans(page, test, owner, student, books):
    go(page, "plans")
    see(page, ".student-empty", "No study plans yet")
    expected = {"by": "BUY_BY", "now": "BUY_NOW", "restock": "WAIT_FOR_RESTOCK", "alternative": "USE_ALTERNATIVE"}
    for label, deadline in (("by", 10), ("now", 4), ("restock", 12), ("alternative", 1)):
        edit_plan(page, books[label], deadline, 5)
        see(page, f'.plan-card[data-recommendation="{expected[label]}"]')
    result = test.call("/api/study-plans", session=student)[0]["data"]
    plan_ids = {plan["bookId"]: plan["id"] for plan in result}
    by = plan_ids[books["by"]]
    edit_plan(page, books["by"], 10, 5, 2, by)
    see(page, "#student-view", "Confirmed extension (student-reported)")
    see(page, "#student-view", "fictional class instructor")
    saved = test.call(f"/api/study-plans/{by}", session=student)[0]["data"]["recommendation"]
    assert saved["latestBuy"] == day_in_manila(7).isoformat() and saved["slackDays"] == 7
    restock = books["restock"]
    test.call(f"/api/provider/books/{restock}/stock", 200, "POST", {"stockOnHand": 6, "reason": "Isolated recalculation"}, owner)
    go(page, "overview")
    see(page, "h1", "Welcome")
    go(page, "plans")
    selector = f'.plan-card:has([data-action="edit-plan"][data-id="{plan_ids[restock]}"])'
    page.wait(f'document.querySelector({json.dumps(selector)})?.dataset.recommendation === "BUY_BY"')

    # Fill the first API page, then verify the dashboard includes the record on the next one.
    for index in range(17):
        test.call("/api/study-plans", 201, "POST", {"bookId": books[f"reference{index}"],
            "deadlineDate": day_in_manila(40).isoformat(), "studyDays": 3}, student)
    go(page, "overview")
    see(page, '.student-stats a[href="#plans"] strong', "21")
    go(page, "plans")
    page.wait('document.querySelectorAll(".plan-card").length === 21')
    action(page, "remove-plan", plan_ids[books["alternative"]])
    see(page, '[data-form="remove-plan"] [type="submit"]')
    page.click('[data-form="remove-plan"] [type="submit"]')
    page.wait('document.querySelectorAll(".plan-card").length === 20')
    print("Study-plan create/edit/remove, all four recommendations, recalculation and full dashboard plan count passed", flush=True)
    return by


def check_checkout(page, test, owner, student, books):
    go(page, "catalog")
    see(page, ".book-grid")
    action(page, "add-book", books["by"])
    action(page, "add-book", books["now"])
    see(page, "#cart-count", "2")
    go(page, "cart")
    field = f'quantity-{books["now"]}'
    see(page, f'#{field}')
    fill(page, field, "1.5")
    page.click(f'form[data-id="{books["now"]}"] [type="submit"]')
    see(page, f'#{field.replace("quantity-", "quantity-error-")}', "whole quantity")
    fill(page, field, "2")
    page.click(f'form[data-id="{books["now"]}"] [type="submit"]')
    see(page, "#cart-count", "3")
    action(page, "checkout")
    see(page, "#student-dialog-body", "375.01")
    test.call(f'/api/provider/books/{books["now"]}', 200, "PATCH", {"priceCentavos": 1251}, owner)
    action(page, "place-order")
    see(page, '[data-action="place-order"]', "Accept updated prices and order")
    see(page, "#student-dialog-body", "375.03")
    assert test.call("/api/orders", session=student)[0]["pagination"]["total"] == 0

    # Drop the browser's response after the real server commits the order.
    page.js('''(() => {
        const send = window.fetch;
        window.testSubmissions = 0;
        window.fetch = async (path, options) => {
            const submitting = new URL(path).pathname === "/api/orders" && options.method === "POST";
            if (submitting) window.testSubmissions++;
            const response = await send(path, options);
            if (submitting && response.status === 201) {
                throw new TypeError("Isolated simulated response loss");
            }
            return response;
        };
    })()''')
    page.js('''(() => {
        const confirm = document.querySelector('[data-action="place-order"]');
        confirm.click();
        confirm.click();
    })()''')
    see(page, '[data-action="place-order"]', "Retry submission")
    assert page.js("window.testSubmissions") == 1
    records = test.call("/api/orders", session=student)[0]["data"]
    assert len(records) == 1 and records[0]["totalCentavos"] == 37503
    placed = records[0]
    page.call("Page.reload")
    see(page, '[data-action="checkout"]', "Review pending submission")
    action(page, "checkout")
    see(page, '[data-action="place-order"]', "Retry submission")
    action(page, "place-order")
    see(page, "#student-dialog-title", placed["orderRef"])
    see(page, "#student-dialog-body", "Awaiting payment at pickup")
    assert test.call("/api/orders", session=student)[0]["pagination"]["total"] == 1
    close_dialog(page)
    print("Multi-book checkout, centavo totals, explicit revised prices and retry after response loss and reload passed", flush=True)
    return placed["id"]


def check_orders(page, test, owner, student, books, order, plan):
    transition(test, order, owner, "PENDING", "CONFIRMED")
    pickup = schedule(test, owner, order, pickup_at(day_in_manila(7)), "Fictional Review Counter", "Bring your order reference")
    assert pickup["pickup"]["localDate"] == day_in_manila(7).isoformat() and pickup["pickup"]["localTime"] == "12:30:00"
    go(page, "orders")
    action(page, "order-details", order)
    see(page, "#student-dialog-body", "Fictional Review Counter")
    see(page, "#student-dialog-body", "Pickup assigned")
    close_dialog(page)
    go(page, "plans")
    see(page, "#student-view", "Timely pickup scheduled")
    see(page, "#student-view", "Collect your reserved copy")
    assert test.call(f"/api/study-plans/{plan}/recommendation", session=student)[0]["data"]["fulfillment"]["hasTimelyScheduledReservation"]
    transition(test, order, owner, "CONFIRMED", "READY_FOR_PICKUP")
    transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED")
    go(page, "orders")
    action(page, "order-details", order)
    see(page, "#student-dialog-body", "375.03")
    see(page, "#student-dialog-body", "Paid")
    assert not page.js('Boolean(document.querySelector(\'[data-action="confirm-cancel"]\'))')
    close_dialog(page)

    go(page, "catalog")
    action(page, "add-book", books["restock"])
    see(page, "#cart-count", "1")
    go(page, "cart")
    action(page, "checkout")
    see(page, "#student-dialog-body", "Pay upon pickup")
    test.call(f'/api/provider/books/{books["restock"]}/stock', 200, "POST",
              {"stockOnHand": 0, "reason": "Isolated concurrent checkout shortage"}, owner)
    action(page, "place-order")
    see(page, "#checkout-feedback", "insufficient available stock")
    close_dialog(page)
    see(page, ".cart-lines", "This title is unavailable")
    assert test.call("/api/orders", session=student)[0]["pagination"]["total"] == 1
    action(page, "remove-book", books["restock"])
    see(page, "#student-view", "Your cart is empty")

    key = "isolated-active-count"
    # Four active orders exceed the three-row dashboard preview.
    for index in range(4):
        response, _ = test.call("/api/orders", 201, "POST", {"idempotencyKey": f"{key}-{index}", "items": [
            {"bookId": books["now"], "quantity": 1, "expectedUnitPriceCentavos": 1251}]}, student)
    cancel_id = response["data"]["id"]
    go(page, "overview")
    page.wait('[...document.querySelectorAll(".student-stats a")].some(entry => entry.textContent === "Active orders4")')
    go(page, "orders")
    action(page, "order-details", cancel_id)
    action(page, "confirm-cancel", cancel_id)
    fill(page, "cancel-reason", "Isolated cancellation")
    page.click('[data-form="cancel"] [type="submit"]')
    see(page, "#student-dialog-body", "Isolated cancellation")
    see(page, "#student-dialog-body", "No payment due")
    close_dialog(page)
    choose(page, "orders-status", "cancelled")
    see(page, f'[data-action="order-details"][data-id="{cancel_id}"]')
    page.wait('document.querySelectorAll(".order-list li").length === 1 && document.getElementById("order-results").getAttribute("aria-busy") === "false"')
    page.click(".order-date-options summary")
    page.width(320)
    assert page.js("document.documentElement.scrollWidth === document.documentElement.clientWidth")
    choose(page, "orders-from", day_in_manila(1).isoformat())
    choose(page, "orders-to", day_in_manila(0).isoformat())
    page.click('[data-form="order-dates"] [type="submit"]')
    see(page, "#order-date-error", "The end date must be on or after the start date.")
    assert page.js('document.activeElement.id === "orders-to"')
    choose(page, "orders-to", "")
    page.click('[data-form="order-dates"] [type="submit"]')
    see(page, "#order-results", "No orders in this view")
    page.click('[data-action="clear-order-dates"]')
    see(page, f'[data-action="order-details"][data-id="{cancel_id}"]')
    assert page.js('document.getElementById("orders-status").value === "cancelled"')
    page.width(1440)
    assert detail(test, student, order)["amountPaidCentavos"] == 37503
    print("Management confirmation/pickup, timely guidance, payment, concurrent stock changes and retained cancellation passed", flush=True)
    return cancel_id


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("--screenshots", type=Path)
    args = parser.parse_args()
    verify_port_free()
    if args.screenshots:
        args.screenshots.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory(prefix="live-student-", dir=Path.cwd() / "build") as temporary:
        root = Path(temporary)
        db = root / "student-review.sqlite3"
        owner_email, owner_password = "review-owner@example.test", token_hex(20)
        provision_owner(args.executable, db, owner_email, owner_password)
        test = CatalogTest(PORT, db)
        with browser_page(root / "browser") as page:
            with server(db, PORT, root):
                page.width(1440)
                student, student_id = enroll(page, token_hex(20))
                go(page, "catalog")
                see(page, "#catalog-results", "Nothing on the shelves yet")
                go(page, "orders")
                see(page, "#order-results", "No orders yet")
                # Verify the recoverable catalog error without changing the service.
                page.js('''(() => {
                    const send = window.fetch;
                    window.fetch = (path, options) => {
                        if (new URL(path).pathname === "/api/books") {
                            window.fetch = send;
                            return Promise.reject(new TypeError("Isolated catalog network error"));
                        }
                        return send(path, options);
                    };
                })()''')
                go(page, "catalog")
                see(page, "#catalog-results", "couldn’t load")
                owner = login(test, owner_email, owner_password)
                books = seed_catalog(test, owner)
                check_catalog(page, test, owner, student, books, args.screenshots)
                plan = check_plans(page, test, owner, student, books)
                order = check_checkout(page, test, owner, student, books)
                cancelled = check_orders(page, test, owner, student, books, order, plan)
                other, _ = test.account("other-student")
                test.call(f"/api/orders/{order}", 404, session=other)
                test.call(f"/api/study-plans/{plan}", 404, session=other)
                test.call("/api/provider/books", 403, "POST", {}, student)
                assert request(PORT, "/provider/", headers={**HTML, "Cookie": student[0]})[0] == 403
            verify_port_free()
            with server(db, PORT, root):
                page.call("Page.navigate", url="about:blank")
                page.wait('location.href === "about:blank"')
                navigate(page, "/student/#plans")
                see(page, "#student-view", "A Guide to Orbits")
                go(page, "orders")
                see(page, f'[data-action="order-details"][data-id="{order}"]')
                see(page, f'[data-action="order-details"][data-id="{cancelled}"]')
                page.media("dark", "reduce")
                for theme in ("light", "dark"):
                    page.js(f'BookTimerTheme.set("{theme}")')
                    for fragment, contents in (("overview", ".student-stats"), ("catalog", ".book-grid"),
                                               ("plans", ".plan-grid"), ("orders", ".order-list"),
                                               ("cart", ".student-empty"), ("profile", ".profile-card")):
                        go(page, fragment)
                        see(page, contents)
                        for width in (320, 375, 768, 1024, 1440):
                            page.width(width)
                            assert page.js('document.documentElement.scrollWidth === document.documentElement.clientWidth'), (theme, fragment, width)
                go(page, "orders")
                see(page, ".order-list")
                page.width(375)
                page.click(".nav-trigger")
                page.key("Escape", 27)
                assert page.js('document.activeElement.classList.contains("nav-trigger")')
                if args.screenshots:
                    screenshot(page, args.screenshots / "student-orders-mobile.png")
                now = int(time())
                test.sql("UPDATE sessions SET created_at=?, last_seen_at=?, expires_at=? WHERE user_id=?",
                         (now - 86401, now - 100, now - 1, student_id))
                page.js('location.hash = "plans"')
                wait_for_path(page, "/login")
                assert request(PORT, "/api/orders", headers={"Cookie": student[0]})[0] == 401
                assert not page.exceptions, [(event["exceptionDetails"].get("url"), event["exceptionDetails"].get("lineNumber"),
                    event["exceptionDetails"].get("exception", {}).get("description", "").splitlines()[:1]) for event in page.exceptions]
    verify_port_free()
    assert not root.exists()
    print("Restart persistence, desktop/mobile, keyboard focus, authorization and session expiry passed. Temporary data removed.", flush=True)


if __name__ == "__main__":
    main()
