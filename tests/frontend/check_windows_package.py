"""Verify an extracted package with Windows-only PATH and disposable local data."""

import argparse
from contextlib import contextmanager
from pathlib import Path
from secrets import token_hex
import os
import signal
import socket
import subprocess
from tempfile import TemporaryDirectory
from threading import Event, Thread
from time import monotonic
from zipfile import ZipFile

import check_live_auth

# Reuse browser interactions at the portable launcher's fixed port.
check_live_auth.PORT = 8080
check_live_auth.ORIGIN = "http://127.0.0.1:8080"
from check_live_auth import PORT, browser_page, open_form, provision_owner, request, sign_in, verify_port_free
from check_live_account import count, notice, preference, update_name
from check_live_covers import preview, student_image
from check_live_management import (check_activation, connected_order, directory_and_reports, inventory_book,
                                   session, student_go)
from check_live_student import enroll, see
from catalog_api_test import CatalogTest
from cover_api_test import png


@contextmanager
def launch(launcher, cwd, open_browser=False):
    command = [launcher] if open_browser else [launcher, "--no-browser"]
    with subprocess.Popen(command, cwd=cwd, creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as process:
        lines = []
        ready = Event()
        expected = "Windows accepted the default-browser launch" if open_browser else "BookTimer is ready"

        def capture():
            for line in process.stdout:
                lines.append(line)
                if expected in line:
                    ready.set()

        reader = Thread(target=capture, daemon=True)
        reader.start()
        try:
            deadline = monotonic() + 22
            while monotonic() < deadline:
                if process.poll() is not None:
                    reader.join(timeout=2)
                    raise AssertionError("Portable startup failed. " + "".join(lines))
                if ready.wait(.1) and request(PORT, "/api/ready")[0] == 200:
                    break
            else:
                raise AssertionError("Portable server did not become ready.")
            yield
        finally:
            if process.poll() is None:
                process.send_signal(signal.CTRL_BREAK_EVENT)
            try:
                process.wait(timeout=18)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
                raise
            finally:
                reader.join(timeout=4)
            output = "".join(lines)
            assert process.returncode == 0, output
            assert "BookTimer is ready" in output and "Stopping BookTimer" in output, output
            assert "did not stop gracefully" not in output, output
            verify_port_free()


def run_command_file(script, cwd):
    command = f'cmd.exe /d /s /c ""{script}""'
    return subprocess.run(command, cwd=cwd, input="\n", capture_output=True, text=True, timeout=8)


def check_port_conflict(install, cwd):
    with socket.socket() as listener:
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        listener.bind(("127.0.0.1", PORT))
        listener.listen()
        result = run_command_file(install / "Start BookTimer.cmd", cwd)
        assert result.returncode == 1 and "8080 is already in use" in result.stderr, result.stderr
        with socket.create_connection(("127.0.0.1", PORT), timeout=2):
            pass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("archive", type=Path)
    parser.add_argument("--open-browser", action="store_true", help="Also open the Windows default browser on first start")
    args = parser.parse_args()
    verify_port_free()
    windows = Path(os.environ["SystemRoot"])
    os.environ["PATH"] = os.pathsep.join(str(path) for path in (windows / "System32", windows))
    with TemporaryDirectory(prefix="portable-review-", dir=Path.cwd() / "build") as temporary:
        root = Path(temporary)
        extracted = root / "BookTimer review \u00e9 \u4e66"
        cwd = root / "Unrelated working directory"
        cwd.mkdir()
        with ZipFile(args.archive) as archive:
            assert archive.testzip() is None
            archive.extractall(extracted)
        install = extracted / "BookTimer-Windows-x64"
        data = install / "data"
        covers = data / "covers"
        assert list(data.iterdir()) == [covers] and not list(covers.iterdir())
        launcher = install / "booktimer-launcher.exe"
        database = data / "booktimer.sqlite3"
        # Inherited development overrides must never redirect the portable copy.
        outside = root / "wrong-db.sqlite3"
        os.environ["BOOKTIMER_DB_PATH"] = str(outside)
        os.environ["BOOKTIMER_COVER_DIR"] = str(root / "wrong-covers")
        os.environ["BOOKTIMER_PORT"] = "8090"
        check_port_conflict(install, cwd)
        with launch(launcher, cwd, args.open_browser):
            assert request(PORT, "/assets/student.css")[0] == 200
            test = CatalogTest(PORT, database)
            for table in ("users", "books", "orders"):
                assert test.sql(f"SELECT COUNT(*) FROM {table}") == [(0,)]
        owner_email, owner_password = "portable-owner@example.test", token_hex(20)
        provision_owner(launcher, database, owner_email, owner_password)
        assert database.is_file() and not outside.exists()
        second = run_command_file(install / "Set Up Owner.cmd", cwd)
        assert second.returncode == 1 and "An Owner already exists" in second.stderr
        cover_fixture = root / "test cover.png"
        cover_fixture.write_bytes(png())

        with browser_page(root / "owner-browser") as owner, browser_page(root / "provider-browser") as provider, browser_page(root / "student-browser") as student_page:
            with launch(launcher, cwd):
                for page in (owner, provider, student_page):
                    page.width(1440)
                open_form(owner, "/login")
                sign_in(owner, owner_email, owner_password, "/provider/")
                owner_session = session(owner)
                assert test.call("/api/books", session=owner_session)[0]["data"] == []
                _, _, provider_session = check_activation(owner, provider, test, owner_session, token_hex(20))
                student, student_id = enroll(student_page, token_hex(20))
                preference(student_page, "restockAlerts", True)
                book = inventory_book(provider, test, owner_session, provider_session, lambda page: preview(page, cover_fixture))
                student_go(student_page, "catalog")
                cover_url = test.read(book, student)["coverUrl"]
                student_image(student_page, cover_url)
                order = connected_order(provider, student_page, test, owner_session, provider_session, student, book, None)
                directory_and_reports(provider, None)
                update_name(student_page, "Fictional Portable Student", student=True)
                count(student_page, 6)
                student_page.click("#notification-trigger")
                notice(student_page, "Order completed")
                student_page.click('[data-notice="all"]')
                count(student_page, 0)
            assert list(covers.glob("*/cover.png"))
            with launch(launcher, cwd):
                student_page.call("Page.reload")
                see(student_page, "#student-menu-name", "Fictional Portable Student")
                student_go(student_page, "catalog")
                student_image(student_page, cover_url)
                count(student_page, 0)
                student_page.click("#notification-trigger")
                notice(student_page, "Order completed")
                assert test.call("/api/profile/notification-preferences", session=student)[0]["data"]["restockAlerts"]
                assert test.call(f"/api/orders/{order}", session=student)[0]["data"]["amountPaidCentavos"] == 35001
                assert test.sql("SELECT COUNT(*) FROM study_plans WHERE student_id=?", (student_id,)) == [(1,)]
        assert not outside.exists() and not (root / "wrong-covers").exists()
    assert not root.exists()
    print("Portable archive, Unicode paths, empty startup, data isolation, Owner setup, connected workflow, restart and graceful shutdown passed.")


if __name__ == "__main__":
    main()
