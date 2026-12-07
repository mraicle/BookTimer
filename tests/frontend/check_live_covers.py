"""Exercise real cover editing and the connected portals in separate Edge profiles."""

import argparse
import json
from pathlib import Path
from secrets import token_hex
from tempfile import TemporaryDirectory

from check_live_account import preference, settings, close_settings, update_name, wait, count, notice, open_notifications
from check_live_auth import PORT, browser_page, open_form, provision_owner, request, server, sign_in, verify_port_free
from check_live_management import (action, check_activation, connected_order, directory_and_reports, inventory_book,
                                   management_close, management_go, session, student_go, submit)
from check_live_student import close_dialog, enroll, see
from catalog_api_test import CatalogTest
from cover_api_test import png


def select_file(page, file):
    page.call("DOM.enable")
    root = page.call("DOM.getDocument")["root"]["nodeId"]
    control = page.call("DOM.querySelector", nodeId=root, selector="#cover-file")["nodeId"]
    assert control
    page.call("DOM.setFileInputFiles", nodeId=control, files=[str(file)])


def preview(page, file):
    select_file(page, file)
    wait(page, 'document.querySelector("#cover-preview img")?.src.startsWith("blob:")')


def show_editor(page, book):
    management_go(page, "inventory")
    action(page, "book", book)
    action(page, "edit-book", book)
    see(page, "#cover-file")


def student_image(page, url):
    wait(page, f'''[...document.querySelectorAll(".book-card img[data-cover-image]")].some(image =>
        image.getAttribute("src") === {json.dumps(url)} && image.complete && image.naturalWidth > 0 && !image.hidden)''')


def check_unicode(provider):
    settings(provider)
    maximum = "\U0001f4da" * 120
    provider.js(f'''(() => {{
        const name = document.getElementById("settings-fullName");
        name.value = {json.dumps(maximum + "x")};
        name.dispatchEvent(new Event("input", {{bubbles:true}}));
    }})()''')
    assert provider.js('document.getElementById("settings-fullName").validationMessage.includes("120")')
    provider.js(f'''(() => {{
        const name = document.getElementById("settings-fullName");
        name.value = {json.dumps(maximum)};
        name.dispatchEvent(new Event("input", {{bubbles:true}}));
    }})()''')
    assert provider.js('document.getElementById("settings-fullName").validity.valid')
    provider.click('[data-settings="profile"] button[type="submit"]')
    see(provider, '[data-settings="profile"] [role="status"]', "Profile saved.")
    assert provider.js('BookTimerApi.session().then(session => Array.from(session.account.fullName).length)') == 120
    close_settings(provider)
    update_name(provider, "Fictional Counter Staff")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("--screenshots", type=Path)
    args = parser.parse_args()
    verify_port_free()
    if args.screenshots:
        args.screenshots.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="live-covers-", dir=Path.cwd() / "build") as temporary:
        root = Path(temporary)
        database = root / "isolated.sqlite3"
        covers = database.with_suffix(".covers")
        original = root / "first.png"
        replacement = root / "replacement.png"
        invalid = root / "invalid.png"
        original.write_bytes(png())
        replacement.write_bytes(png((64, 116, 143)))
        invalid.write_bytes(b"Not a PNG")
        email, password = "cover-owner-browser@example.test", token_hex(20)
        provision_owner(args.executable, database, email, password)
        test = CatalogTest(PORT, database)
        with browser_page(root / "owner") as owner, browser_page(root / "provider") as provider, browser_page(root / "student") as page:
            with server(database, PORT, root):
                for browser in (owner, provider, page):
                    browser.width(1440)
                open_form(owner, "/login")
                sign_in(owner, email, password, "/provider/")
                owner_session = session(owner)
                _, _, provider_session = check_activation(owner, provider, test, owner_session, token_hex(20))
                student, _ = enroll(page, token_hex(20))
                check_unicode(provider)
                preference(page, "restockAlerts", True)

                def choose_cover(browser):
                    select_file(browser, invalid)
                    see(browser, "#cover-feedback", "valid PNG")
                    preview(browser, original)
                    if args.screenshots:
                        browser.screenshot(args.screenshots / "cover-editor-desktop.png")

                book = inventory_book(provider, test, owner_session, provider_session, choose_cover)
                student_go(page, "catalog")
                first = test.read(book, student)["coverUrl"]
                student_image(page, first)
                show_editor(provider, book)
                preview(provider, replacement)
                submit(provider, "book")
                wait(provider, f'document.querySelector("#management-dialog-body img")?.getAttribute("src") !== {json.dumps(first)} && document.getElementById("management-dialog-title").textContent.includes("Atlas")')
                latest = test.read(book, student)["coverUrl"]
                assert latest != first
                student_image(page, latest)
                assert request(PORT, first, headers={"Cookie": student[0]})[0] == 404
                management_close(provider)
                if args.screenshots:
                    page.width(375)
                    page.screenshot(args.screenshots / "student-cover-mobile.png")
                    page.width(1440)
                action(page, "book-details", book)
                wait(page, 'document.querySelector("#student-dialog-body img")?.naturalWidth > 0')
                close_dialog(page)

                order = connected_order(provider, page, test, owner_session, provider_session, student, book, None)
                directory_and_reports(provider, None)
                count(page, 6)
                open_notifications(page)
                notice(page, "Order completed")
                page.key("Escape", 27)
                assert test.call(f"/api/orders/{order}", session=student)[0]["data"]["amountPaidCentavos"] == 35001
            verify_port_free()
            with server(database, PORT, root):
                page.call("Page.reload")
                student_go(page, "catalog")
                student_image(page, latest)
                stored = covers / latest.rsplit("/", 1)[1] / "cover.png"
                assert stored.resolve().is_relative_to(root.resolve())
                stored.unlink()
                page.call("Page.reload")
                wait(page, 'Boolean(document.querySelector(".book-card [data-cover-fallback]:not([hidden])"))')
                show_editor(provider, book)
                provider.click('input[name="removeCover"]')
                submit(provider, "book")
                wait(provider, 'Boolean(document.querySelector("#management-dialog-body [data-cover-fallback]:not([hidden])") && document.getElementById("management-dialog-title").textContent.includes("Atlas"))')
                wait(page, '!document.querySelector(".book-card img[data-cover-image]") && Boolean(document.querySelector(".book-card [data-cover-fallback]:not([hidden])"))')
                assert test.read(book, student)["coverUrl"] is None
                assert not any(browser.exceptions for browser in (owner, provider, page)), "Unexpected browser exceptions"
    verify_port_free()
    assert not root.exists()
    print("Cover selection, cross-portal replacement, restart, missing-file fallback, removal, Unicode and connected fulfillment passed.")


if __name__ == "__main__":
    main()
