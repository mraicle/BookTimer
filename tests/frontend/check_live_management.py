"""Verify the live management and Student portals in separate Edge profiles."""

import argparse
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
from secrets import token_hex
from tempfile import TemporaryDirectory

from check_live_auth import (
    HTML, PORT, bearer_cookie, browser_page, fill, navigate, open_form, provision_owner,
    request, server, sign_in, submission_result, verify_port_free, wait_for_path,
)
from check_live_student import action as click_action, choose as select_value, close_dialog as close_student, edit_plan, enroll, go as student_route, see
from catalog_api_test import CatalogTest
from order_api_test import day_in_manila, detail, schedule, transition


def management_go(page, section, heading=None):
    labels = {"overview": "Management overview", "inventory": "Inventory", "orders": "Orders", "pickups": "Pickups",
              "students": "Students", "reports": "Reports", "settings": "Profile settings", "staff": "Staff & Access Management"}
    page.call("Page.bringToFront")
    page.js(f"location.hash = {json.dumps(section)}")
    page.wait(f'document.querySelector("#management-view h1")?.textContent === {json.dumps(heading or labels[section])}')


def management_close(page):
    page.key("Escape", 27)
    page.wait('!document.getElementById("management-dialog").open && !document.getElementById("management-dialog-body").children.length')


def student_go(page, section):
    page.call("Page.bringToFront")
    student_route(page, section)


def action(page, name, record=None):
    page.call("Page.bringToFront")
    click_action(page, name, record)


def choose(page, field, value):
    page.wait(f'Boolean(document.getElementById({json.dumps(field)})?.getClientRects().length)')
    select_value(page, field, value)


def submit(page, form):
    selector = f'[data-form="{form}"] [type="submit"]'
    see(page, selector)
    page.click(selector)


def session(page):
    return bearer_cookie(page), page.js('BookTimerApi.session().then(session => session.csrfToken)')


def change_access(page, person, target, expected):
    page.call("Page.bringToFront")
    selector = f'[data-action="change-access"][data-id="{person}"][data-target="{target}"]'
    see(page, selector)
    page.click(selector)
    fill(page, "reason", "Isolated staff access verification")
    submit(page, "access")
    page.wait('!document.getElementById("management-dialog").open')
    badge = {"Disabled": ".badge-neutral", "Active": ".badge-ready", "Revoked": ".badge-danger"}[expected]
    page.wait(f'[...document.querySelectorAll(".staff-list li")].some(row => row.textContent.includes("Fictional Counter Staff") && row.querySelector({json.dumps(badge)})?.textContent.includes({json.dumps(expected)}))')


def issue(page, email):
    action(page, "invite")
    fill(page, "email", email)
    submit(page, "invite")
    see(page, "#invitation-code")
    secret = page.js('document.getElementById("invitation-code").textContent')
    assert len(secret) == 64
    assert page.js('''(() => {
        const value = document.getElementById("invitation-code").textContent;
        return !location.href.includes(value) && [localStorage, sessionStorage].every(storage =>
            Object.values(storage).every(entry => !entry.includes(value)));
    })()''')
    management_close(page)
    assert page.js('!document.getElementById("invitation-code")')
    return secret


def check_activation(owner, provider, test, owner_session, password):
    management_go(owner, "staff")
    see(owner, ".staff-list", "Last active Owner")
    assert not owner.js('Boolean(document.querySelector(\'[data-action="change-access"]\'))')
    issue(owner, "discard-invitation@example.test")
    pending = test.call("/api/owner/staff/invitations?status=PENDING", session=owner_session)[0]["data"]
    assert len(pending) == 1 and "secret" not in pending[0]
    action(owner, "revoke-invite", pending[0]["id"])
    fill(owner, "reason", "Isolated invitation revocation")
    submit(owner, "revoke-invite")
    see(owner, ".staff-history", "Revoked")
    email = "browser-provider@example.test"
    code = issue(owner, email)
    open_form(provider, "/activate")
    for field, value in (("email", email), ("full-name", "Fictional Counter Staff"), ("secret", code),
                         ("password", password), ("confirm-password", password)):
        fill(provider, field, value)
    provider.click(".submit-button")
    submission_result(provider, "success")
    provider.click("#auth-status + a")
    wait_for_path(provider, "/login")
    sign_in(provider, email, password, "/provider/")
    staff = session(provider)
    provider_id = provider.js('BookTimerApi.session().then(session => session.account.id)')
    assert not provider.js('Boolean(document.querySelector(".preview-strip, #scenario-dialog"))')
    management_go(provider, "staff", "Profile settings")
    see(provider, "#management-view", "Staff access is available to Owners")
    test.call("/api/owner/staff", 403, session=staff)
    test.call("/api/owner/staff/invitations", 403, "POST", {"email": "denied@example.test"}, staff)
    print("Owner invitation issuance and revocation, one-time display, Provider activation and Owner-only authorization passed", flush=True)
    return email, provider_id, staff


def inventory_book(page, test, owner_session, provider_session, select_cover=None):
    management_go(page, "inventory")
    see(page, "#filter-results", "The catalog is empty")
    action(page, "add-book")
    for field, value in (("title", "Fictional Atlas of Orbits"), ("author", "Example Author"), ("price", "350.01"),
                         ("stockOnHand", "8")):
        fill(page, field, value)
    page.click(".optional-fields summary")
    fill(page, "course", "Example Program")
    fill(page, "subject", "Fictional Lunar Studies")
    if select_cover:
        select_cover(page)
    submit(page, "book")
    see(page, ".inventory-list", "Fictional Atlas of Orbits")
    book = test.listing(provider_session)["data"][0]
    assert book["priceCentavos"] == 35001 and book["available"] == 8
    book_id = book["id"]
    action(page, "stock", book_id)
    test.call(f"/api/provider/books/{book_id}/stock", 200, "POST", {"stockOnHand": 9, "reason": "Isolated concurrent adjustment"}, owner_session)
    fill(page, "count", "7")
    fill(page, "reason", "Counted copies during review")
    submit(page, "stock")
    see(page, "[data-form-error]", "Physical stock changed")
    assert test.read(book_id, provider_session)["stockOnHand"] == 9
    page.click('[data-form="stock"] [data-action="stock"]')
    page.wait('document.getElementById("count")?.value === "9"')
    fill(page, "count", "7")
    fill(page, "reason", "Counted copies during review")
    submit(page, "stock")
    see(page, "#management-dialog-body", "On hand7")
    action(page, "restock", book_id)
    choose(page, "date", day_in_manila(10).isoformat())
    submit(page, "restock")
    see(page, "#management-dialog-body", "Expected restock")
    assert test.read(book_id, provider_session)["restockDate"] == day_in_manila(10).isoformat()
    action(page, "archive", book_id)
    fill(page, "reason", "Isolated temporary archive")
    submit(page, "archive")
    see(page, "#management-dialog-body", "Archived")
    action(page, "archive", book_id)
    see(page, "#management-dialog-title", "Restore")
    submit(page, "archive")
    see(page, "#management-dialog-body", "In stock")
    management_close(page)
    choose(page, "inventory-query", "Lunar Studies")
    see(page, ".result-count", "1 title")
    choose(page, "inventory-course", "Unrelated Course")
    see(page, "#filter-results", "No matching titles")
    action(page, "clear-filters")
    see(page, ".inventory-list", "Fictional Atlas of Orbits")
    print("Live inventory creation, filters, cents, stock conflict, restock, archive and restore passed", flush=True)
    return book_id


def student_checkout(page, test, student, book, price):
    student_go(page, "catalog")
    see(page, ".book-grid", "Fictional Atlas of Orbits")
    action(page, "add-book", book)
    see(page, "#cart-count", "1")
    student_go(page, "cart")
    action(page, "checkout")
    see(page, "#student-dialog-body", "Pay upon pickup")
    action(page, "place-order")
    see(page, "#student-dialog-body", "Awaiting payment at pickup")
    placed = test.call("/api/orders?pageSize=1", session=student)[0]["data"][0]
    assert placed["totalCentavos"] == price
    close_student(page)
    return placed["id"]


def move(page, order, target, expected, reason=None):
    selector = f'[data-action="transition"][data-id="{order}"][data-target="{target}"]'
    see(page, selector)
    page.click(selector)
    see(page, '[data-form="transition"]')
    if reason:
        fill(page, "reason", reason)
    submit(page, "transition")
    see(page, ".order-detail-summary", expected)


def schedule_in_browser(page, order, day, location, text="Bring your order reference"):
    action(page, "schedule", order)
    see(page, "#location")
    assert page.js('Number(document.getElementById("location").dataset.textLimit)') == 160
    choose(page, "date", day.isoformat())
    choose(page, "time", "12:30")
    fill(page, "location", location)
    fill(page, "instructions", text)


def connected_order(provider, student_page, test, owner_session, provider_session, student, book, pictures):
    student_go(student_page, "plans")
    edit_plan(student_page, book, 10, 2)
    see(student_page, '[data-recommendation="BUY_BY"]')
    order = student_checkout(student_page, test, student, book, 35001)
    management_go(provider, "inventory")
    action(provider, "book", book)
    action(provider, "edit-book", book)
    see(provider, "#price")
    fill(provider, "price", "399.99")
    submit(provider, "book")
    see(provider, "#management-dialog-body", "399.99")
    management_close(provider)

    management_go(provider, "orders")
    choose(provider, "orders-query", "Fictional Atlas")
    action(provider, "order", order)
    see(provider, ".order-detail-summary", "Pending")
    move(provider, order, "CONFIRMED", "Confirmed")
    stock = test.read(book, provider_session)
    assert (stock["stockOnHand"], stock["reservedStock"], stock["available"]) == (7, 1, 6)
    provider.call("Emulation.setTimezoneOverride", timezoneId="America/Los_Angeles")
    pickup_day = day_in_manila(3)
    schedule_in_browser(provider, order, pickup_day, "Fictional Counter A")
    submit(provider, "schedule")
    see(provider, "#management-dialog-body", "Pickup assigned")
    assert detail(test, student, order)["pickup"]["scheduledAt"] == f"{pickup_day.isoformat()}T04:30:00Z"
    schedule_in_browser(provider, order, pickup_day, "Fictional Counter B")
    schedule(test, owner_session, order, f"{pickup_day.isoformat()}T04:45:00Z", "Fictional Concurrent Counter")
    submit(provider, "schedule")
    see(provider, "[data-form-error]", "pickup schedule changed")
    assert detail(test, student, order)["pickup"]["location"] == "Fictional Concurrent Counter"
    provider.click('[data-form="schedule"] [data-action="schedule"]')
    page_location = json.dumps("Fictional Concurrent Counter")
    provider.wait(f'document.getElementById("location")?.value === {page_location}')
    choose(provider, "time", "13:00")
    fill(provider, "location", "Fictional Counter B")
    submit(provider, "schedule")
    see(provider, "#management-dialog-body", "Pickup rescheduled")
    see(provider, "#management-dialog-body", "Previous pickup")
    assert detail(test, student, order)["pickup"]["localTime"] == "13:00:00"

    student_go(student_page, "plans")
    see(student_page, "#student-view", "Timely pickup scheduled")
    student_go(student_page, "orders")
    action(student_page, "order-details", order)
    see(student_page, "#student-dialog-body", "Fictional Counter B")
    close_student(student_page)
    management_close(provider)
    management_go(provider, "overview")
    see(provider, "#management-view", "Fictional Counter B")
    if pictures:
        provider.screenshot(pictures / "management-overview-desktop.png")
    management_go(provider, "orders")
    action(provider, "order", order)
    see(provider, ".order-detail-summary", "Confirmed")
    move(provider, order, "READY_FOR_PICKUP", "Ready for pickup")
    move(provider, order, "COMPLETED", "Completed")
    see(provider, "#management-dialog-body", "350.01")
    assert detail(test, student, order)["amountPaidCentavos"] == 35001
    finished = test.read(book, provider_session)
    assert (finished["stockOnHand"], finished["reservedStock"], finished["available"]) == (6, 0, 6)
    management_close(provider)
    print("Connected browser order, reservation, Manila pickup and revision conflict, Student guidance and payment passed", flush=True)
    return order


def queues(provider, student_page, test, owner_session, provider_session, student, book):
    cancelled = student_checkout(student_page, test, student, book, 39999)
    management_go(provider, "orders")
    action(provider, "refresh")
    action(provider, "order", cancelled)
    see(provider, ".order-detail-summary", "Pending")
    cancel_control = f'[data-action="transition"][data-id="{cancelled}"][data-target="CANCELLED"]'
    provider.click(cancel_control)
    see(provider, '[data-form="transition"]')
    transition(test, cancelled, owner_session, "PENDING", "CONFIRMED")
    fill(provider, "reason", "Isolated stale cancellation")
    submit(provider, "transition")
    see(provider, "[data-form-error]", "changed")
    assert detail(test, student, cancelled)["status"] == "CONFIRMED"
    provider.click('[data-form="transition"] [data-action="order"]')
    see(provider, ".order-detail-summary", "Confirmed")
    move(provider, cancelled, "CANCELLED", "Cancelled", "Isolated counter cancellation")
    see(provider, "#management-dialog-body", "Isolated counter cancellation")
    management_close(provider)
    assert test.read(book, provider_session)["reservedStock"] == 0
    rejected = student_checkout(student_page, test, student, book, 39999)
    action(provider, "refresh")
    action(provider, "order", rejected)
    move(provider, rejected, "REJECTED", "Rejected", "Isolated counter rejection")
    see(provider, "#management-dialog-body", "Isolated counter rejection")
    management_close(provider)
    overdue = student_checkout(student_page, test, student, book, 39999)
    action(provider, "refresh")
    action(provider, "order", overdue)
    move(provider, overdue, "CONFIRMED", "Confirmed")
    when = (datetime.now(timezone.utc) + timedelta(seconds=3)).strftime("%Y-%m-%dT%H:%M:%SZ")
    schedule(test, provider_session, overdue, when, "Fictional overdue counter")
    management_close(provider)
    provider.wait(f'Date.now() > Date.parse({json.dumps(when)}) + 1100')
    management_go(provider, "pickups")
    see(provider, "#management-view", "Overdue · reservation retained")
    assert test.read(book, provider_session)["reservedStock"] == 1
    print("Cancellation and rejection retain history, and an overdue pickup retains its reservation", flush=True)
    return cancelled, rejected


def directory_and_reports(page, pictures):
    management_go(page, "students")
    choose(page, "students-query", "LIVE-STUDENT")
    choose(page, "students-course", "Example Program")
    choose(page, "students-yearLevel", "Year 2")
    see(page, ".records-panel", "Fictional Learner")
    action(page, "student")
    see(page, "#management-dialog-body", "Order history")
    see(page, "#management-dialog-body", "Completed")
    assert not page.js('Boolean(document.querySelector("#management-dialog-body input"))')
    management_close(page)
    management_go(page, "reports")
    today = day_in_manila(0).isoformat()
    choose(page, "reports-from", today)
    choose(page, "reports-to", today)
    see(page, "#filter-results", "350.01")
    see(page, "#filter-results", "1 copy")
    see(page, "#filter-results", "Current operations")
    choose(page, "reports-from", day_in_manila(1).isoformat())
    see(page, "#filter-results", "end date must be on or after")
    choose(page, "reports-from", today)
    see(page, "#filter-results", "350.01")
    if pictures:
        page.js('BookTimerTheme.set("dark")')
        page.width(375)
        page.screenshot(pictures / "management-reports-mobile.png")
        page.width(1440)
    print("Read-only Student directory and Manila reporting with authoritative revenue and quantities passed", flush=True)


def layouts(page):
    page.media("dark", "reduce")
    for theme in ("light", "dark"):
        page.js(f'BookTimerTheme.set("{theme}")')
        for section, element in (("overview", ".metric-grid"), ("orders", ".order-list"), ("inventory", ".inventory-list"),
                                 ("pickups", ".pickup-list"), ("students", ".records-panel"), ("reports", ".reports-metrics"),
                                 ("staff", ".staff-list"), ("settings", ".manage-facts")):
            management_go(page, section)
            see(page, element)
            for width in (320, 375, 768, 1024, 1440):
                page.width(width)
                assert page.js('document.documentElement.scrollWidth === document.documentElement.clientWidth'), (theme, section, width)
    page.width(375)
    page.click(".nav-trigger")
    page.key("Escape", 27)
    assert page.js('document.activeElement.classList.contains("nav-trigger")')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("--screenshots", type=Path)
    args = parser.parse_args()
    verify_port_free()
    if args.screenshots:
        args.screenshots.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="live-management-", dir=Path.cwd() / "build") as temporary:
        workdir = Path(temporary)
        database = workdir / "isolated.sqlite3"
        email, password = "browser-owner@example.test", token_hex(20)
        provision_owner(args.executable, database, email, password)
        test = CatalogTest(PORT, database)
        with browser_page(workdir / "owner") as owner, browser_page(workdir / "provider") as provider, browser_page(workdir / "student") as student_page:
            with server(database, PORT, workdir):
                for page in (owner, provider, student_page):
                    page.width(1440)
                open_form(owner, "/login")
                sign_in(owner, email, password, "/provider/")
                owner_session = session(owner)
                provider_password = token_hex(20)
                provider_email, provider_id, staff = check_activation(owner, provider, test, owner_session, provider_password)
                student, _ = enroll(student_page, token_hex(20))
                student_go(student_page, "catalog")
                see(student_page, "#catalog-results", "Nothing on the shelves yet")
                book = inventory_book(provider, test, owner_session, staff)
                order = connected_order(provider, student_page, test, owner_session, staff, student, book, args.screenshots)
                cancelled, rejected = queues(provider, student_page, test, owner_session, staff, student, book)
                directory_and_reports(provider, args.screenshots)
                test.call("/api/provider/orders", 403, session=student)
                test.call(f"/api/provider/orders/{order}/transition", 403, "POST", {}, student)
                test.call(f"/api/provider/orders/{order}/pickup", 403, "PUT", {}, student)
                assert request(PORT, "/provider/", headers={**HTML, "Cookie": student[0]})[0] == 403
                assert request(PORT, "/assets/management-preview.js")[0] == 404
                management_go(owner, "settings")
                management_go(owner, "staff")
                see(owner, ".staff-list", "Fictional Counter Staff")
                change_access(owner, provider_id, "DISABLE", "Disabled")
                assert request(PORT, "/api/auth/me", headers={"Cookie": staff[0]})[0] == 401
                change_access(owner, provider_id, "RESTORE", "Active")
                navigate(provider, "/provider/")
                wait_for_path(provider, "/login")
                sign_in(provider, provider_email, provider_password, "/provider/")
                restored = bearer_cookie(provider)
                change_access(owner, provider_id, "REVOKE", "Revoked")
                assert request(PORT, "/api/auth/me", headers={"Cookie": restored})[0] == 401
                provider.js('void BookTimerApi.session().catch(() => {})')
                wait_for_path(provider, "/login")
                see(owner, ".staff-history:last-child", "Revoked")
                if args.screenshots:
                    owner.screenshot(args.screenshots / "management-staff-desktop.png")
            verify_port_free()
            with server(database, PORT, workdir):
                owner.call("Page.navigate", url="about:blank")
                owner.wait('location.href === "about:blank"')
                navigate(owner, "/provider/#reports")
                see(owner, "#filter-results", "350.01")
                assert [detail(test, student, value)["status"] for value in (order, cancelled, rejected)] == ["COMPLETED", "CANCELLED", "REJECTED"]
                assert test.read(book, owner_session)["reservedStock"] == 1
                layouts(owner)
                assert all(not page.exceptions for page in (owner, provider, student_page)), "Unexpected browser runtime exception"
    verify_port_free()
    assert not workdir.exists()
    print("Staff access invalidation, restart persistence, role guards, and responsive layouts passed. Temporary data removed.", flush=True)


if __name__ == "__main__":
    main()
