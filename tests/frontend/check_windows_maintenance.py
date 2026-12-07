"""Portable backup, restoration and upgrade checks against disposable installations."""

from contextlib import closing, contextmanager
import ctypes
from ctypes import wintypes
from hashlib import sha256
import json
import os
from pathlib import Path
from secrets import token_hex
from shutil import copytree
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from check_windows_package import PORT, launch, provision_owner, request, verify_port_free
from catalog_api_test import CatalogTest
from cover_api_test import png
from order_api_test import book, checkout, day_in_manila, detail, item, pickup_at, schedule, submission, transition


DB = Path("data/booktimer.sqlite3")
OWNER = "maintenance-owner@example.test"


def command(install, mode, backup=None, expect=None):
    env = os.environ.copy()
    if backup is not None:
        env["BOOKTIMER_BACKUP_SOURCE"] = str(backup)
    result = subprocess.run([install / "booktimer.exe", mode], cwd=install.parent, env=env,
                            capture_output=True, text=True, timeout=30)
    if expect:
        assert result.returncode == 1 and expect in result.stderr, (mode, result.stdout, result.stderr)
    else:
        assert result.returncode == 0, (mode, result.stdout, result.stderr)
    return result.stdout


def latest_backup(install, label="backup"):
    return sorted((install / "backups").glob(f"{label}-*"))[-1]


def login(test, email, password):
    result, headers = test.call("/api/auth/login", 200, "POST", {"email": email, "password": password})
    return headers["Set-Cookie"].split(";", 1)[0], result["data"]["csrfToken"]


def seed(install, cwd, password):
    provision_owner(install / "booktimer-launcher.exe", install / DB, OWNER, password)
    test = CatalogTest(PORT, install / DB)
    with launch(install / "booktimer-launcher.exe", cwd):
        owner = login(test, OWNER, password)
        student, student_id = test.account("maintenance-student")
        title = book(test, owner, "Fictional Backup Review", price=35001)
        headers = {"Content-Type": "image/png", "Origin": test.origin, "Cookie": owner[0], "X-CSRF-Token": owner[1]}
        assert request(PORT, f"/api/provider/books/{title}/cover", "PUT", png(), headers)[0] == 200
        test.call("/api/study-plans", 201, "POST", {"bookId": title, "deadlineDate": day_in_manila(9).isoformat(), "studyDays": 2}, student)
        order = checkout(test, student, submission("maintenance", item(title, price=35001)))["id"]
        transition(test, order, owner, "PENDING", "CONFIRMED")
        schedule(test, owner, order, pickup_at(day_in_manila(2)))
        transition(test, order, owner, "CONFIRMED", "READY_FOR_PICKUP")
        transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED")
        read_headers = {"Origin": test.origin, "Cookie": student[0], "X-CSRF-Token": student[1]}
        assert request(PORT, "/api/notifications/read-all", "POST", headers=read_headers)[0] == 204
        test.call(f"/api/provider/books/{title}/archive", 200, "POST", {"reason": "Isolated review"}, owner)
        url = test.read(title, student)["coverUrl"]
        cover = request(PORT, url, headers={"Cookie": student[0]})
        assert cover[0] == 200
        command(install, "backup", expect="installation is busy")
        command(install, "restore", install / "unused", expect="installation is busy")
    return test, student, student_id, order, url, cover[2]


def rehash(backup, relative):
    manifest = backup / "manifest.txt"
    lines = manifest.read_text(encoding="ascii").splitlines()
    checksum = sha256((backup / relative).read_bytes()).hexdigest()
    manifest.write_bytes(("\n".join(f"{checksum}  {relative}" if line.endswith(f"  {relative}") else line
                                    for line in lines) + "\n").encode("ascii"))


def bad_copies(root, selected, install):
    bad = root / "damaged"
    copytree(selected, bad)
    manifest = bad / "manifest.txt"
    original = manifest.read_bytes()
    manifest.write_bytes(original.replace(b"format=1", b"format=9"))
    command(install, "verify-backup", bad, "unsupported format")
    manifest.write_bytes(original + b"bad  ../outside\n")
    command(install, "restore", bad, "SHA-256")
    manifest.write_bytes(original)
    db = bad / DB
    with db.open("ab") as file:
        file.write(b"checksum damage")
    command(install, "verify-backup", bad, "SHA-256")
    db.write_bytes((selected / DB).read_bytes())
    with closing(sqlite3.connect(db)) as database:
        database.execute("PRAGMA user_version=99")
    rehash(bad, DB.as_posix())
    command(install, "restore", bad, "unsupported BookTimer database schema")
    db.write_bytes((selected / DB).read_bytes())
    manifest.write_bytes(original)
    with closing(sqlite3.connect(db)) as database, database:
        database.execute("UPDATE notifications SET user_id = 999999")
    rehash(bad, DB.as_posix())
    command(install, "verify-backup", bad, "foreign-key")
    db.write_bytes((selected / DB).read_bytes())
    manifest.write_bytes(original)
    cover, = (bad / "data/covers").glob("*/cover.png")
    png_bytes = cover.read_bytes()
    cover.write_bytes(png_bytes[:24])
    rehash(bad, cover.relative_to(bad).as_posix())
    command(install, "restore", bad, "PNG")
    cover.unlink()
    manifest.write_bytes(original)
    command(install, "verify-backup", bad, "missing")


@contextmanager
def hold_windows_path(path, share, disposition, flags):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                  wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.CreateFileW(str(path), 0x80000000, share, None, disposition, flags, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        kernel.CloseHandle(handle)


def blocked_start(install, expected):
    result = subprocess.run([install / "booktimer-launcher.exe", "--no-browser"], cwd=install.parent,
                            capture_output=True, text=True, timeout=18)
    assert result.returncode == 1 and expected in result.stderr, result.stderr
    verify_port_free()


def main():
    archive_path = Path(sys.argv[1]).resolve()
    windows = Path(os.environ["SystemRoot"])
    os.environ["PATH"] = os.pathsep.join(str(path) for path in (windows / "System32", windows))
    verify_port_free()
    with TemporaryDirectory(prefix="maintenance-review-", dir=Path.cwd() / "build") as temporary:
        root = Path(temporary)
        installs = []
        with ZipFile(archive_path) as archive:
            assert archive.testzip() is None
            for group in ("Source", "Restore", "Legacy"):
                folder = root / (group + " with spaces \u00e9 \u4e66")
                archive.extractall(folder)
                installs.append(folder / "BookTimer-Windows-x64")
        source, target, legacy = installs
        assert (source / "Maintenance.cmd").is_file() and (source / "docs/MAINTENANCE.md").is_file()
        password = token_hex(20)
        test, student, student_id, order, cover_url, cover = seed(source, root, password)
        with closing(sqlite3.connect(source / DB)) as journal:
            assert journal.execute("PRAGMA journal_mode").fetchone() == ("wal",)
            journal.execute("UPDATE users SET section='WAL snapshot' WHERE id=?", (student_id,))
            journal.commit()
            assert (source / "data/booktimer.sqlite3-wal").stat().st_size > 0
            command(source, "backup")
        selected = latest_backup(source)
        command(source, "backup")
        assert len(list((source / "backups").glob("backup-*"))) == 2
        command(source, "verify-backup", selected)
        bad_copies(root, selected, target)
        assert not (target / DB).exists()
        print("Offline WAL snapshot, unique names, checksums, formats, foreign keys and cover validation passed.", flush=True)

        with hold_windows_path(target / ".booktimer.lock", 0, 4, 0x80):
            blocked_start(target, "installation is busy")
        command(target, "restore", selected)
        clone = CatalogTest(PORT, target / DB)
        with launch(target / "booktimer-launcher.exe", root):
            assert login(clone, OWNER, password)
            status, _, body = request(PORT, "/api/auth/me", headers={"Cookie": student[0]})
            assert status == 200 and json.loads(body)["data"]["account"]["section"] == "WAL snapshot"
            assert len(clone.call("/api/study-plans", session=student)[0]["data"]) == 1
            assert detail(clone, student, order)["amountPaidCentavos"] == 35001
            assert clone.call("/api/notifications/unread-count", session=student)[0]["data"]["unreadCount"] == 0
            assert len(clone.call("/api/notifications", session=student)[0]["data"]) > 0
            assert request(PORT, cover_url, headers={"Cookie": student[0]})[2] == cover

        clone.sql("UPDATE users SET section='Current target' WHERE id=?", (student_id,))
        with hold_windows_path(target / "data", 3, 3, 0x02000000):
            command(target, "restore", selected, "could not access or move a file")
        recovery = latest_backup(target, "recovery")
        command(target, "verify-backup", recovery)
        assert clone.sql("SELECT section FROM users WHERE id=?", (student_id,)) == [("Current target",)]
        (target / "data").rename(target / ".booktimer-previous-data")
        blocked_start(target, "interrupted restore")
        assert not (target / "data").exists()
        command(target, "recover")
        assert clone.sql("SELECT section FROM users WHERE id=?", (student_id,)) == [("Current target",)]
        command(target, "restore", selected)
        assert clone.sql("SELECT section FROM users WHERE id=?", (student_id,)) == [("WAL snapshot",)]
        print("Separate-install restore, sharing failure, preserved recovery, and interrupted-restore recovery passed.", flush=True)

        columns = "id,role,student_id,email,full_name,course,year_level,section,password_hash,active,created_at,updated_at"
        owner = test.sql(f"SELECT {columns} FROM users WHERE role='owner'")[0]
        with closing(sqlite3.connect(legacy / DB)) as database, database:
            database.executescript(Path("database/migrations/001_initial.sql").read_text(encoding="utf-8"))
            database.execute(f"INSERT INTO users({columns}) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", owner)
            database.execute("PRAGMA application_id=0x424B544D")
            database.execute("PRAGMA user_version=1")
        command(legacy, "backup")
        legacy_backup = latest_backup(legacy)
        command(target, "restore", legacy_backup)
        with launch(target / "booktimer-launcher.exe", root):
            assert clone.sql("PRAGMA user_version") == [(4,)]
            assert login(clone, OWNER, password)
            assert clone.sql("SELECT COUNT(*) FROM order_payments") == [(0,)]
        assert CatalogTest(PORT, legacy / DB).sql("PRAGMA user_version") == [(1,)]
        command(legacy, "verify-backup", legacy_backup)
    assert not root.exists()
    print("Schema 1 backup restored and upgraded to schema 4. Temporary maintenance installations removed.")


if __name__ == "__main__":
    main()
