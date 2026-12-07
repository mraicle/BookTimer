"""Exercise real BookTimer authentication over its loopback HTTP origin in Edge."""

from contextlib import contextmanager, suppress
import argparse
import base64
import json
from pathlib import Path
from secrets import token_hex
import socket
import subprocess
import sys
from tempfile import TemporaryDirectory
from time import monotonic, sleep
from urllib.request import urlopen

from browser import BrowserPage, edge_binary

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from server_test import request, server


PORT = 8081
ORIGIN = f"http://127.0.0.1:{PORT}"
HTML = {"Accept": "text/html"}


def verify_port_free():
    with socket.socket() as guard:
        guard.bind(("127.0.0.1", PORT))


@contextmanager
def browser_page(profile):
    browser = subprocess.Popen(
        [str(edge_binary()), "--headless=new", "--disable-gpu", "--no-first-run", "--disable-background-networking",
         "--disable-background-timer-throttling", "--disable-renderer-backgrounding", "--disable-backgrounding-occluded-windows",
         "--disable-sync", "--remote-debugging-port=0", f"--user-data-dir={profile}", "about:blank"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    page = None
    try:
        endpoint = profile / "DevToolsActivePort"
        deadline = monotonic() + 12
        while page is None:
            assert browser.poll() is None and monotonic() < deadline, "Edge failed to start"
            try:
                lines = endpoint.read_text().splitlines()
                if not lines or not lines[0].isdigit():
                    raise ValueError("No DevTools port yet")
                with urlopen(f"http://127.0.0.1:{lines[0]}/json/list", timeout=1) as response:
                    url = next(tab["webSocketDebuggerUrl"] for tab in json.load(response)
                               if tab["type"] == "page" and "webSocketDebuggerUrl" in tab)
                page = BrowserPage(url)
            except (OSError, ValueError, StopIteration):
                sleep(.1)
        page.call("Page.enable")
        page.call("Runtime.enable")
        yield page
    finally:
        if page:
            with suppress(OSError, ValueError):
                page.call("Browser.close")
            page.stream.close()
            page.socket.close()
        elif browser.poll() is None:
            browser.terminate()
        try:
            browser.wait(timeout=10)
        except subprocess.TimeoutExpired:
            browser.kill()
            browser.wait(timeout=5)


def navigate(page, path):
    page.call("Page.navigate", url=ORIGIN + path)


def wait_for_path(page, path):
    page.wait(f'location.pathname === {json.dumps(path)} && document.readyState === "complete"')


def open_form(page, path):
    page.call("Page.bringToFront")
    navigate(page, path)
    wait_for_path(page, path)
    page.wait('document.getElementById("auth-controls")?.disabled === false')


def fill(page, field, value):
    page.call("Page.bringToFront")
    page.wait(f'Boolean(document.getElementById({json.dumps(field)})?.getClientRects().length)')
    page.js(f'document.getElementById({json.dumps(field)}).select()')
    page.call("Input.insertText", text=value)


def submission_result(page, result):
    page.wait(f'document.getElementById("auth-status")?.dataset.result === {json.dumps(result)} && '
              'document.getElementById("auth-form").getAttribute("aria-busy") === "false"')


def sign_in(page, email, password, destination):
    fill(page, "email", email)
    fill(page, "password", password)
    page.click(".submit-button")
    wait_for_path(page, destination)
    if destination == "/student/":
        page.wait('document.getElementById("student-actions")?.hidden === false && document.querySelector("h1")?.textContent.startsWith("Welcome")')
    else:
        page.wait('document.getElementById("management-actions")?.hidden === false && Boolean(document.querySelector(".metric-grid"))')


def sign_out(page):
    page.click(".avatar")
    page.click("#sign-out")
    wait_for_path(page, "/login")


def bearer_cookie(page):
    cookies = page.call("Network.getCookies", urls=[ORIGIN])["cookies"]
    session = next((cookie for cookie in cookies if cookie["name"] == "booktimer_session"), None)
    assert session and session["httpOnly"] and session["sameSite"] == "Strict", "Missing protected session cookie"
    return "booktimer_session=" + session["value"]


def check_revoked(cookie, path):
    assert request(PORT, "/api/auth/me", headers={"Cookie": cookie})[0] == 401
    code, headers, _ = request(PORT, path, headers={**HTML, "Cookie": cookie})
    assert code == 303 and headers["Location"] == "/login"


def screenshot(page, path):
    page.js("scrollTo(0, 0)")
    sleep(.25)
    width, height = page.js("[innerWidth, Math.max(innerHeight, document.documentElement.scrollHeight)]")
    result = page.call("Page.captureScreenshot", format="png", captureBeyondViewport=True,
                       clip={"x": 0, "y": 0, "width": width, "height": height, "scale": 1})
    path.write_bytes(base64.b64decode(result["data"]))


def check_layouts(page, screenshots):
    page.media("light", "reduce")
    for path in ("/login", "/register", "/activate"):
        open_form(page, path)
        assert not page.js('Boolean(document.querySelector("#fill-sample, .preview-note, '
                           'script[src*=prototype], a[href*=preview]"))')
        for theme in ("light", "dark"):
            page.js(f'BookTimerTheme.set("{theme}")')
            for width in (320, 375, 768, 1024, 1440):
                page.width(width)
                size = page.js('''(() => ({
                    width: innerWidth, fits: document.documentElement.scrollWidth === document.documentElement.clientWidth,
                    split: getComputedStyle(document.querySelector(".auth-brand")).display !== "none",
                    targets: [...document.querySelectorAll("#auth-form input, button")].filter(e => e.offsetHeight)
                       .every(e => e.getBoundingClientRect().height >= 43.99),
                    reduced: getComputedStyle(document.querySelector(".auth-content")).animationName === "none"
                }))()''')
                assert size == {"width": width, "fits": True, "split": width >= 1024,
                                "targets": True, "reduced": True}, (path, theme, size)
                if screenshots and width in (375, 1440):
                    screenshot(page, screenshots / f"{path[1:]}-{theme}-{width}.png")
        print(f"{path} passed five widths, light and dark, and reduced motion", flush=True)

    page.width(375)
    open_form(page, "/login")
    page.key("Tab", 9)
    assert page.js('document.activeElement.classList.contains("skip-link")')
    page.key("Enter", 13)
    assert page.js('document.activeElement.id === "main"')
    page.click(".theme-trigger")
    page.click('input[value="system"]')
    page.key("Escape", 27)
    assert page.js('document.activeElement.classList.contains("theme-trigger")')
    page.media("dark", "reduce")
    page.wait('document.documentElement.dataset.theme === "dark" && BookTimerTheme.preference === "system"')
    open_form(page, "/activate")
    assert page.js('document.documentElement.dataset.theme === "dark" && BookTimerTheme.preference === "system"')
    page.media()
    page.width(1280)


def check_student(page, email, password):
    open_form(page, "/register")
    page.click(".submit-button")
    submission_result(page, "error")
    assert page.js('document.activeElement.id === "full-name"')
    for field, value in (("email", email), ("full-name", "Fictional Student"), ("student-id", "LIVE-REVIEW"),
                         ("course", "Example Program"), ("year-level", "Year 1"), ("section", "A"),
                         ("password", password), ("confirm-password", "Different confirmation")):
        fill(page, field, value)
    page.click(".submit-button")
    submission_result(page, "error")
    assert page.js('document.activeElement.id === "confirm-password"')
    fill(page, "confirm-password", password)
    page.click(".submit-button")
    submission_result(page, "success")
    assert request(PORT, "/api/auth/me")[0] == 401
    page.click('#auth-status + a')
    wait_for_path(page, "/login")

    fill(page, "email", email)
    fill(page, "password", "Wrong fictional test password")
    page.click(".submit-button")
    submission_result(page, "error")
    assert page.js('document.getElementById("auth-status").textContent.includes("Email or password is incorrect")')
    sign_in(page, email, password, "/student/")
    assert page.js('document.getElementById("student-menu-name").textContent === "Fictional Student"')
    assert not page.js('Boolean(document.querySelector(".preview-strip, #scenario-dialog"))')
    page.call("Page.reload")
    page.wait('document.getElementById("student-menu-name")?.textContent === "Fictional Student"')
    assert page.js('document.cookie.includes("booktimer_session=")') is False
    assert page.js('Object.keys(localStorage).every(key => key === "booktimer.appearance") && sessionStorage.length === 0')

    csrf_denial = page.js('''fetch("/api/profile/appearance", {
        method: "PATCH", headers: {"Content-Type": "application/json"}, body: '{"appearance":"dark"}'
    }).then(async response => [response.status, (await response.json()).error.code])''')
    assert csrf_denial == [403, "CSRF_REJECTED"]
    # A fresh session cookie leaves the page's original in-memory CSRF value stale.
    sign_in_body = json.dumps({"email": email, "password": password})
    rotate = page.js('fetch("/api/auth/login", {method:"POST",headers:{"Content-Type":"application/json"},'
                     f'body:JSON.stringify({sign_in_body})' + '}).then(response => response.status)')
    assert rotate == 200
    saved = page.js('BookTimerApi.request("/api/profile/appearance", {method:"PATCH",body:{appearance:"dark"}})'
                    '.then(result => result.appearance)')
    assert saved == "dark"
    navigate(page, "/")
    wait_for_path(page, "/student/")
    page.wait('document.documentElement.dataset.theme === "dark"')
    page.click(".avatar")
    page.click('[data-dialog-open="appearance-dialog"]')
    page.click('#student-theme input[value="system"]')
    page.wait('document.querySelector("#student-theme").disabled === false && BookTimerTheme.preference === "system"')
    page.key("Escape", 27)
    assert page.js('document.activeElement.classList.contains("avatar")')
    cookie = bearer_cookie(page)
    assert request(PORT, "/provider/", headers={**HTML, "Cookie": cookie})[0] == 403
    navigate(page, "/provider/")
    wait_for_path(page, "/provider/")
    assert page.js('document.querySelector("h1").textContent === "Access denied" && !document.getElementById("management-actions")')
    navigate(page, "/")
    wait_for_path(page, "/student/")
    page.wait('document.getElementById("student-actions")?.hidden === false')
    sign_out(page)
    check_revoked(cookie, "/student/")
    navigate(page, "/student/")
    wait_for_path(page, "/login")
    print("Student browser registration, validation, login, reload, CSRF recovery and logout passed", flush=True)


def check_staff(page, owner_email, owner_password):
    sign_in(page, owner_email, owner_password, "/provider/")
    assert page.js('document.getElementById("account-role").textContent === "Owner"')
    assert request(PORT, "/student/", headers={**HTML, "Cookie": bearer_cookie(page)})[0] == 403
    provider_email = "live-provider@example.test"
    provider_password = token_hex(20)
    invitation = page.js('BookTimerApi.request("/api/owner/staff/invitations", {method:"POST",body:{email:'
                         + json.dumps(provider_email) + '}})')
    assert invitation["invitation"]["role"] == "provider"
    secret = invitation["secret"]
    sign_out(page)

    open_form(page, "/activate")
    for field, value in (("email", provider_email), ("full-name", "Fictional Provider"), ("secret", "0" * 64),
                         ("password", provider_password), ("confirm-password", provider_password)):
        fill(page, field, value)
    page.click(".submit-button")
    submission_result(page, "error")
    assert page.js('document.getElementById("auth-status").textContent.includes("invitation")')
    for field, value in (("secret", secret), ("password", provider_password), ("confirm-password", provider_password)):
        fill(page, field, value)
    page.click(".submit-button")
    submission_result(page, "success")
    assert page.js('!location.search && !location.hash && !document.getElementById("secret").value')
    page.click("#auth-status + a")
    wait_for_path(page, "/login")
    sign_in(page, provider_email, provider_password, "/provider/")
    assert page.js('document.getElementById("account-role").textContent === "Provider"')
    cookie = bearer_cookie(page)
    assert request(PORT, "/student/", headers={**HTML, "Cookie": cookie})[0] == 403
    assert request(PORT, "/api/owner/staff", headers={"Cookie": cookie})[0] == 403

    def owner_post(path, payload, extra=None):
        headers = {"Origin": ORIGIN, "Content-Type": "application/json", **(extra or {})}
        return request(PORT, path, "POST", json.dumps(payload).encode(), headers)

    code, headers, body = owner_post("/api/auth/login", {"email": owner_email, "password": owner_password})
    assert code == 200
    csrf = json.loads(body)["data"]["csrfToken"]
    provider_id = page.js('BookTimerApi.session().then(session => session.account.id)')
    code, _, _ = owner_post(f"/api/owner/staff/{provider_id}/access",
                           {"action": "DISABLE", "reason": "Isolated browser verification"},
                           {"Cookie": headers["Set-Cookie"].split(";", 1)[0], "X-CSRF-Token": csrf})
    assert code == 200
    page.js('void BookTimerApi.session().catch(() => {})')
    wait_for_path(page, "/login")
    check_revoked(cookie, "/provider/")
    print("Owner browser login, API invitation, Provider browser activation and revoked-session routing passed", flush=True)


def provision_owner(executable, database, email, password):
    helper = Path(__file__).with_name("owner_console.py")
    result = subprocess.run(
        [sys.executable, "-B", str(helper)], input=json.dumps([str(executable.resolve()), str(database), email, password]),
        text=True, capture_output=True, timeout=40, creationflags=subprocess.CREATE_NO_WINDOW,
    )
    if result.returncode:
        diagnostic = result.stderr.strip().splitlines()
        detail = diagnostic[-1] if diagnostic else f"exit={result.returncode}"
        raise RuntimeError(f"Initial Owner could not be provisioned through the CLI. {detail}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("--screenshots", type=Path)
    args = parser.parse_args()
    verify_port_free()
    screenshots = args.screenshots
    if screenshots:
        screenshots.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="live-auth-", dir=Path.cwd() / "build") as temporary:
        workdir = Path(temporary)
        database = workdir / "isolated.sqlite3"
        owner_email, owner_password = "live-owner@example.test", token_hex(20)
        provision_owner(args.executable, database, owner_email, owner_password)
        with server(database, PORT, workdir), browser_page(workdir / "browser") as page:
            for path in ("/assets/prototype.js", "/frontend/auth/login.html", "/frontend/student/index.html",
                         "/frontend/provider/index.html", "/frontend/development.html", "/.git/config", "/data/booktimer.sqlite3",
                         "/assets/unknown.js", "/assets/%2e%2e/.git/config"):
                assert request(PORT, path)[0] == 404, path
            assert request(PORT, "/", headers=HTML)[1]["Location"] == "/login"
            assert request(PORT, "/student/", headers=HTML)[1]["Location"] == "/login"
            check_layouts(page, screenshots)
            check_student(page, "live-student@example.test", token_hex(20))
            check_staff(page, owner_email, owner_password)
            assert not page.exceptions, "Unexpected browser runtime exception"
    verify_port_free()
    assert not workdir.exists()
    print("Restricted assets verified. Test server stopped and temporary database and browser profile removed.", flush=True)


if __name__ == "__main__":
    main()
