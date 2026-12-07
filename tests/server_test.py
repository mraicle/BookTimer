"""Exercise the compiled server over loopback using temporary SQLite files."""

from contextlib import closing, contextmanager
from http.client import HTTPConnection
import json
import os
from pathlib import Path
import signal
import socket
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory
from time import monotonic, sleep


EXECUTABLE = Path(sys.argv[1]).resolve()
TABLES = {
    "users", "books", "study_plans", "orders", "order_items", "order_history",
    "pickups", "inventory_history", "notifications", "sessions", "security_audit",
    "order_submissions", "order_payments", "pickup_revisions",
    "staff_invitations", "staff_access_history", "notification_preferences", "missed_pickup_events",
}


def request(port, path, method="GET", body=None, headers=None):
    with closing(HTTPConnection("127.0.0.1", port, timeout=5)) as connection:
        connection.request(method, path, body=body, headers=headers or {})
        response = connection.getresponse()
        return response.status, dict(response.getheaders()), response.read()


def environment(database, port):
    return {**os.environ, "BOOKTIMER_DB_PATH": str(database), "BOOKTIMER_PORT": str(port),
            "BOOKTIMER_COVER_DIR": str(database.with_suffix(".covers"))}


def start_until_ready(process, port):
    deadline = monotonic() + 8
    while monotonic() < deadline:
        if process.poll() is not None:
            raise AssertionError(f"Server exited during startup: {process.communicate()[0]}")
        try:
            if request(port, "/api/ready")[0] == 200:
                return
        except OSError:
            pass
        sleep(.07)
    raise AssertionError("Server did not become ready on loopback")


@contextmanager
def server(database, port, workdir, login_attempts=20, logs=None, cover_directory=None):
    flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
    env = {**environment(database, port), "BOOKTIMER_LOGIN_ATTEMPTS": str(login_attempts)}
    if cover_directory is not None:
        env["BOOKTIMER_COVER_DIR"] = str(cover_directory)
    with subprocess.Popen([EXECUTABLE], cwd=workdir, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, creationflags=flags) as process:
        try:
            start_until_ready(process, port)
            yield process
        finally:
            if process.poll() is None:
                try:
                    process.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT)
                    output, _ = process.communicate(timeout=6)
                    assert process.returncode == 0, output
                    if logs is not None:
                        logs.append(output)
                    if sys.exc_info()[0] is not None and output:
                        print(output, file=sys.stderr, end="")
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait(timeout=5)


def json_status(port, path, expected, method="GET", body=None):
    code, headers, data = request(port, path, method, body)
    assert code == expected, (path, code, data)
    assert headers["Content-Type"].startswith("application/json"), headers
    assert headers["X-Content-Type-Options"] == "nosniff", headers
    return json.loads(data)


def assert_empty(path):
    with closing(sqlite3.connect(path)) as database:
        tables = {row[0] for row in database.execute("SELECT name FROM sqlite_schema WHERE type = 'table'")}
        assert tables == TABLES, tables
        assert all(database.execute(f"SELECT count(*) FROM {table}").fetchone() == (0,) for table in TABLES)
        assert database.execute("PRAGMA user_version").fetchone() == (4,)
        assert database.execute("PRAGMA journal_mode").fetchone() == ("wal",)


def assert_startup_failure(database, port, workdir):
    result = subprocess.run([EXECUTABLE], cwd=workdir, env=environment(database, port), capture_output=True, text=True, timeout=8)
    assert result.returncode != 0, result
    assert "database initialization failed" in result.stderr, result
    assert str(database) not in result.stderr, result


def main():
    with TemporaryDirectory(prefix="server-test-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]

        path = workdir / "data" / "isolated.sqlite3"
        with server(path, port, workdir):
            assert_empty(path)
            assert json_status(port, "/api/health", 200) == {"data": {"status": "ok"}}
            assert json_status(port, "/api/ready", 200) == {"data": {"status": "ready"}}
            landing_code, landing_headers, _ = request(port, "/")
            assert landing_code == 303 and landing_headers["Location"] == "/login"
            login_status, login_headers, login_page = request(port, "/login")
            assert login_status == 200 and b"Welcome back" in login_page and b'/assets/tokens.css' in login_page
            assert "frame-ancestors 'none'" in login_headers["Content-Security-Policy"]
            for asset, mime in (("tokens.css", "text/css"), ("components.css", "text/css"), ("theme.js", "text/javascript")):
                code, headers, body = request(port, f"/assets/{asset}")
                assert code == 200 and headers["Content-Type"].startswith(mime) and body, asset
            assert request(port, "/api/health", "HEAD")[2] == b""
            assert request(port, "/api/ready", "OPTIONS")[0] == 204
            assert json_status(port, "/api/health", 405, "POST")["error"]["code"] == "METHOD_NOT_ALLOWED"
            assert json_status(port, "/api/health", 400, body=b"unexpected")["error"]["code"] == "BAD_REQUEST"
            for target in ("/api/unknown", "/api/database", "/README.md", "/.git/config", "/.env",
                           "/data/isolated.sqlite3", "/database/migrations/001_initial.sql", "/setup-test/main.cpp",
                           "/assets/../.git/config", "/assets/%2e%2e/data/isolated.sqlite3",
                           "/frontend/auth/prototype.js", "/auth/login.html", "/student/index.html", "/provider/index.html"):
                assert json_status(port, target, 404) == {
                    "error": {"code": "NOT_FOUND", "message": "The resource was not found.", "fields": {}}}
            with socket.create_connection(("127.0.0.1", port), timeout=4) as connection:
                connection.sendall(b"GET /api/health HTTP/1.1\r\nConnection: close\r\n\r\n")
                assert connection.recv(4096).startswith(b"HTTP/1.1 400")
            with closing(sqlite3.connect(path)) as database, database:
                database.execute("BEGIN IMMEDIATE")
                database.execute("INSERT INTO books(title, author, price_centavos, stock_on_hand, created_at, updated_at) "
                                 "VALUES (?, ?, ?, ?, ?, ?)", ("Restart fixture", "Fictional author", 4321, 2, "test", "test"))
                assert json_status(port, "/api/ready", 200) == {"data": {"status": "ready"}}
        print("HTTP diagnostics, protocol error, static allowlist and first startup/shutdown passed")

        with server(path, port, workdir):
            with closing(sqlite3.connect(path)) as database:
                assert database.execute("SELECT title, price_centavos FROM books").fetchall() == [("Restart fixture", 4321)]
                assert database.execute("PRAGMA user_version").fetchone() == (4,)
                database.execute("DROP TABLE pickups")
            assert json_status(port, "/api/ready", 503)["error"]["code"] == "DATABASE_UNAVAILABLE"
            assert json_status(port, "/api/health", 200)["data"]["status"] == "ok"
        print("Application restart preserved the fixture and schema version; readiness detected schema loss")

        barrier = workdir / "existing-file"
        barrier.touch()
        assert_startup_failure(barrier / "invalid.sqlite3", port, workdir)
        unrelated = workdir / "unrelated.sqlite3"
        with closing(sqlite3.connect(unrelated)) as database:
            database.execute("CREATE TABLE other_app(id INTEGER)")
        assert_startup_failure(unrelated, port, workdir)
        with closing(sqlite3.connect(unrelated)) as database:
            assert database.execute("SELECT name FROM sqlite_schema WHERE type = 'table'").fetchall() == [("other_app",)]
        with closing(sqlite3.connect(path)) as database:
            database.execute("PRAGMA user_version = 99")
        assert_startup_failure(path, port, workdir)
        with closing(sqlite3.connect(path)) as database:
            assert database.execute("PRAGMA user_version").fetchone() == (99,)
            assert database.execute("SELECT title FROM books").fetchall() == [("Restart fixture",)]
        print("Invalid path, unrelated database and newer schema were safely rejected")


if __name__ == "__main__":
    main()
