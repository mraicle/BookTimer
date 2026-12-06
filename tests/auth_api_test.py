"""Exercise the live authentication API using fictional accounts in isolated files."""

from contextlib import closing
import json
from pathlib import Path
import re
import socket
import sqlite3
import subprocess
from tempfile import TemporaryDirectory
from time import time

from server_test import EXECUTABLE, environment, request, server


PASSWORD = "  Fictional π passphrase with spaces  "
NEW_PASSWORD = "新" * 64
UNRELATED = "Incorrect fictional password"


def student(email="student@example.test", student_id="AUTH-1", **overrides):
    return {"email": email, "studentId": student_id, "fullName": "Fictional Learner", "course": "Example Program",
            "yearLevel": "Year 1", "section": "A", "password": PASSWORD, **overrides}


def main():
    with TemporaryDirectory(prefix="auth-api-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]
        origin = f"http://127.0.0.1:{port}"
        path = workdir / "isolated.sqlite3"
        logs = []
        sensitive = [PASSWORD, NEW_PASSWORD]

        def call(path, status, method="GET", data=None, session=None, add_origin=True, csrf=True, extra=None, raw=None):
            headers = {}
            if method != "GET" and add_origin:
                headers["Origin"] = origin
            if session:
                headers["Cookie"] = session[0]
                if csrf and method != "GET":
                    headers["X-CSRF-Token"] = session[1]
            body = raw
            if data is not None or raw is not None:
                headers["Content-Type"] = "application/json"
                if data is not None:
                    body = json.dumps(data, ensure_ascii=False).encode("utf-8")
            headers.update(extra or {})
            code, response_headers, output = request(port, path, method, body, headers)
            assert code == status, (path, code, output)
            assert "Access-Control-Allow-Origin" not in response_headers
            assert response_headers["Cache-Control"] == "no-store"
            if code == 204:
                assert output == b""
                return response_headers, None
            assert response_headers["Content-Type"].startswith("application/json")
            text = output.decode("utf-8")
            assert all(value not in text for value in sensitive), "Unexpected credential in HTTP body"
            response = json.loads(text)
            assert set(response) == ({"data"} if status < 400 else {"error"}), response
            return response_headers, response

        def register(data, status=201, **kwargs):
            return call("/api/auth/register", status, "POST", data, **kwargs)[1]

        def login(email="student@example.test", password=PASSWORD, status=200, **kwargs):
            headers, response = call("/api/auth/login", status, "POST", {"email": email, "password": password}, **kwargs)
            if status != 200:
                assert "Set-Cookie" not in headers
                return response
            cookie = headers["Set-Cookie"]
            assert "; Path=/; HttpOnly; SameSite=Strict; Max-Age=86400" in cookie
            assert "Secure" not in cookie, "Loopback HTTP development cookie cannot require TLS"
            pair = cookie.split(";", 1)[0]
            token = pair.split("=", 1)[1]
            assert re.fullmatch(r"[0-9a-f]{64}", token)
            assert token not in json.dumps(response)
            sensitive.append(token)
            data = response["data"]
            assert re.fullmatch(r"[0-9a-f]{64}", data["csrfToken"])
            return (pair, data["csrfToken"]), data

        def sql(statement, args=()):
            with closing(sqlite3.connect(path)) as db, db:
                return db.execute(statement, args).fetchall()

        # Reproduce the Phase 6A schema as it existed, then boot the new application over it.
        initial = Path(__file__).resolve().parents[1] / "database/migrations/001_initial.sql"
        with closing(sqlite3.connect(path)) as db:
            db.executescript(initial.read_text(encoding="utf-8"))
            db.execute(f"PRAGMA application_id = {0x424B544D}")
            db.execute("PRAGMA user_version = 1")
            db.execute("INSERT INTO books(title, author, price_centavos, stock_on_hand, created_at, updated_at) "
                       "VALUES ('Phase 6A fixture', 'Fictional author', 100, 1, 'test', 'test')")
            db.commit()

        with server(path, port, workdir, logs=logs):
            assert sql("PRAGMA user_version") == [(2,)]
            assert sql("SELECT title FROM books") == [("Phase 6A fixture",)]
            assert sql("SELECT count(*) FROM users") == [(0,)]
            call("/api/auth/me", 401)
            call("/api/profile/appearance", 401)
            call("/student/", 401)
            register(student(), 403, add_origin=False)
            register(student(), 403, extra={"Origin": "https://unrelated.example.test"})
            register(student(), 400, extra={"Host": "unrelated.example.test"})
            for override in ({"email": "bad address"}, {"studentId": "use@no"}, {"password": "short"},
                             {"password": "a" * 257}, {"password": "123456789012345\x00"},
                             {"fullName": " "}, {"yearLevel": 1}, {"role": "owner"}, {"role": "provider"}):
                register(student(**override), 422)
            call("/api/auth/register", 400, "POST", raw=b"{")
            call("/api/auth/login", 400, "POST", raw=b'{"email":"a","email":"b","password":"c"}')
            call("/api/auth/login", 415, "POST", raw=b"a=b", extra={"Content-Type": "application/x-www-form-urlencoded"})
            call("/api/auth/login", 413, "POST", raw=b" " * 8193)

            account = register(student(" Student@EXAMPLE.TEST "))["data"]["account"]
            assert account["role"] == "student" and account["email"] == "student@example.test"
            register(student("STUDENT@example.test", "AUTH-2"), 409)
            register(student("other@example.test", "AUTH-1"), 409)
            register(student("provider@example.test", "AUTH-2"))
            register(student("owner@example.test", "AUTH-3"))
            register(student("disabled@example.test", "AUTH-4"))
            sql("UPDATE users SET role = 'provider' WHERE email = 'provider@example.test'")
            sql("UPDATE users SET role = 'owner' WHERE email = 'owner@example.test'")
            sql("UPDATE users SET active = 0 WHERE email = 'disabled@example.test'")
            hashes = [row[0] for row in sql("SELECT password_hash FROM users")]
            assert len(hashes) == 4 and len(set(hashes)) == 4 and all(item.startswith("$argon2id$") for item in hashes)
            sensitive.extend(hashes)

            missing = login("unknown@example.test", status=401)
            assert missing == login(password=UNRELATED, status=401) == login("disabled@example.test", status=401)
            login(status=403, add_origin=False)
            session, details = login("STUDENT@example.test")
            assert details["destination"] == "/student/" and details["account"] == account
            newest_digest = sql("SELECT token_hash FROM sessions ORDER BY id DESC LIMIT 1")[0][0]
            assert len(newest_digest) == 64 and newest_digest not in session[0] and newest_digest != session[1]
            call("/student/", 200, session=session)
            call("/provider/", 403, session=session)
            call("/provider/staff/", 403, session=session)
            provider, details = login("provider@example.test")
            assert details["destination"] == "/provider/" and "studentId" not in details["account"]
            call("/provider/", 200, session=provider)
            call("/student/", 403, session=provider)
            call("/provider/staff/", 403, session=provider)
            owner, details = login("owner@example.test")
            assert details["destination"] == "/provider/" and details["account"]["role"] == "owner"
            call("/provider/staff/", 200, session=owner)
            call("/api/profile", 422, "PATCH", {"course": "Forbidden staff field"}, session=provider)
            print("Registration validation, unique IDs, generic login, salts, and all three role gates passed")

            call("/api/profile", 403, "PATCH", {"fullName": "New Name"}, session=session, csrf=False)
            call("/api/profile", 403, "PATCH", {"fullName": "New Name"}, session=session, extra={"X-CSRF-Token": provider[1]})
            call("/api/profile", 403, "PATCH", {"fullName": "New Name"}, session=session, add_origin=False)
            for field in ("email", "studentId", "role", "active"):
                call("/api/profile", 422, "PATCH", {field: "blocked"}, session=session)
            update = {"fullName": "Updated Fictional Name", "course": "A Course", "yearLevel": "Year 2", "section": "B"}
            profile = call("/api/profile", 200, "PATCH", update, session=session)[1]["data"]["account"]
            assert all(profile[key] == value for key, value in update.items())
            assert call("/api/auth/me", 200, session=session)[1]["data"]["csrfToken"] == session[1]
            call("/api/profile/appearance", 422, "PATCH", {"appearance": "unknown"}, session=session)
            call("/api/profile/appearance", 200, "PATCH", {"appearance": "dark"}, session=session)
            old_session = session
            session, _ = login(session=old_session)
            assert session != old_session
            call("/api/auth/me", 401, session=old_session)
            call("/api/auth/logout", 403, "POST", session=session, csrf=False)
            headers, _ = call("/api/auth/logout", 204, "POST", session=session)
            assert "Max-Age=0" in headers["Set-Cookie"]
            call("/api/auth/me", 401, session=session)
            sql("UPDATE users SET active = 0 WHERE email = 'provider@example.test'")
            call("/api/auth/me", 401, session=provider)
            sql("UPDATE users SET active = 1 WHERE email = 'provider@example.test'")
            call("/api/auth/me", 401, session=provider)

            idle, _ = login()
            current_time = int(time())
            sql("UPDATE sessions SET created_at = ?, last_seen_at = ?, expires_at = ? WHERE id = (SELECT max(id) FROM sessions)",
                (current_time - 3600, current_time - 1801, current_time + 80000))
            call("/api/auth/me", 401, session=idle)
            expired, _ = login()
            sql("UPDATE sessions SET created_at = ?, last_seen_at = ?, expires_at = ? WHERE id = (SELECT max(id) FROM sessions)",
                (current_time - 86401, current_time - 2, current_time - 1))
            call("/api/auth/me", 401, session=expired)
            session, _ = login()
            parallel, _ = login()
            call("/api/auth/change-password", 401, "POST", {"currentPassword": UNRELATED, "newPassword": NEW_PASSWORD}, session=session)
            call("/api/auth/change-password", 204, "POST", {"currentPassword": PASSWORD, "newPassword": NEW_PASSWORD}, session=session)
            call("/api/auth/me", 401, session=session)
            call("/api/auth/me", 401, session=parallel)
            login(status=401)
            persisted, _ = login(password=NEW_PASSWORD)
            assert sql("SELECT event_type FROM security_audit") == [("PASSWORD_CHANGED",)]
            print("CSRF, profile fields, appearance, rotation, logout, revocation, idle/absolute expiry and password changes passed")

        with server(path, port, workdir, login_attempts=2, logs=logs):
            data = call("/api/auth/me", 200, session=persisted)[1]["data"]["account"]
            assert data["appearance"] == "dark" and data["fullName"] == "Updated Fictional Name"
            login(password=UNRELATED, status=401)
            login("unknown@example.test", status=401)
            assert login(password=NEW_PASSWORD, status=429)["error"]["code"] == "RATE_LIMITED"
        assert all(value not in log for value in sensitive for log in logs)
        assert all("password_hash" not in log for log in logs)
        print("Phase 6A upgrade, restart persistence, rate limiting and clean application logs passed")

        blank = workdir / "cli.sqlite3"
        result = subprocess.run([EXECUTABLE, "provision-owner"], cwd=workdir, env=environment(blank, port),
                                input=f"cli@example.test\nFictional Owner\n{PASSWORD}\n{PASSWORD}\n",
                                encoding="utf-8", capture_output=True, timeout=8)
        assert result.returncode != 0 and "interactive" in result.stderr
        with closing(sqlite3.connect(blank)) as db:
            assert db.execute("SELECT count(*) FROM users").fetchone() == (0,)
        print("Owner CLI rejected redirected password input")


if __name__ == "__main__":
    main()
