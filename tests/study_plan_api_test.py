"""Test real study-plan HTTP routes and persistence using an isolated SQLite database."""

from datetime import date, datetime, timedelta, timezone
from pathlib import Path
import socket
from tempfile import TemporaryDirectory

from catalog_api_test import CatalogTest
from server_test import request, server


MANILA = timezone(timedelta(hours=8))
PLANS = "/api/study-plans"


def plan(test, path, session):
    return test.call(path, session=session)[0]["data"]


def error(test, path, status, code, method="GET", body=None, session=None, **options):
    output, _ = test.call(path, status, method, body, session, **options)
    assert output["error"]["code"] == code, (path, status, code)
    return output


def remove_plan(test, path, session):
    headers = {"Cookie": session[0], "X-CSRF-Token": session[1], "Origin": test.origin}
    status, response_headers, body = request(test.port, path, "DELETE", headers=headers)
    assert status == 204 and not body and response_headers["Cache-Control"] == "no-store"


def assert_reference_date(test, path, student):
    before = datetime.now(MANILA).date()
    rec = plan(test, path, student)
    after = datetime.now(MANILA).date()
    today = date.fromisoformat(rec["referenceDate"])
    assert before <= today <= after
    assert rec["slackDays"] == (date.fromisoformat(rec["latestBuy"]) - today).days
    return rec


def check_access_and_validation(test, student, staff, fields):
    error(test, PLANS, 401, "AUTH_REQUIRED")
    error(test, PLANS, 401, "AUTH_REQUIRED", "POST", fields)
    error(test, PLANS, 403, "FORBIDDEN", session=staff)
    error(test, PLANS, 403, "FORBIDDEN", "POST", fields, staff)
    error(test, PLANS, 403, "ORIGIN_REJECTED", "POST", fields, student, origin=False)
    error(test, PLANS, 403, "CSRF_REJECTED", "POST", fields, student, csrf=False)
    error(test, PLANS, 400, "BAD_REQUEST", "POST", session=student, raw=b'{"studyDays":2,"studyDays":3}')
    for key in ("bookId", "deadlineDate", "studyDays"):
        body = {name: value for name, value in fields.items() if name != key}
        response = error(test, PLANS, 422, "VALIDATION_ERROR", "POST", body, student)
        assert key in response["error"]["fields"]
    for changes in (
        {"bookId": 0}, {"bookId": 2**63}, {"bookId": 2**64 + 1}, {"bookId": "1"},
        {"deadlineDate": "1900-02-29"}, {"deadlineDate": "2100-01-01"}, {"deadlineDate": "1899-12-31"},
        {"deadlineDate": "2028-02-29T00:00:00Z"}, {"deadlineDate": None}, {"studyDays": -1},
        {"studyDays": 10001}, {"studyDays": 1.0}, {"studyDays": False}, {"studyDays": "1"},
        {"confirmedExtensionDays": -1}, {"confirmedExtensionDays": 10001}, {"confirmedExtensionDays": None},
        {"extensionNote": "x" * 241}, {"extensionNote": "A\u0000B"}, {"extensionNote": ["bad"]},
        {"studentId": 1}, {"referenceDate": "1900-01-01"}, {"unconfirmedExtensionDays": 7},
        {"extensionStatus": "approved"}, {"availableStock": 10},
    ):
        error(test, PLANS, 422, "VALIDATION_ERROR", "POST", {**fields, **changes}, student)
    error(test, PLANS, 404, "NOT_FOUND", "POST", {**fields, "bookId": 999999}, student)
    for query in ("page=0", "pageSize=101", "page=1&page=2", "referenceDate=1900-01-01", "page=1%00", "pageSize"):
        error(test, f"{PLANS}?{query}", 422, "VALIDATION_ERROR", session=student)
    assert test.sql("SELECT count(*) FROM study_plans") == [(0,)]


def check_plan(test, book, staff, student, student_id, other, other_id):
    book_id = book["id"]
    deadline = datetime.now(MANILA).date() + timedelta(days=14)
    fields = {"bookId": book_id, "deadlineDate": deadline.isoformat(), "studyDays": 5}
    empty = {"data": [], "pagination": {"page": 1, "pageSize": 20, "total": 0}}
    assert test.call(PLANS, session=student)[0] == empty
    check_access_and_validation(test, student, staff, fields)
    created, headers = test.call(PLANS, 201, "POST", fields, student)
    saved = created["data"]
    path = f"{PLANS}/{saved['id']}"
    rec_path = path + "/recommendation"
    assert headers["Location"] == path and saved["deadlineDate"] == deadline.isoformat()
    assert saved["confirmedExtensionDays"] == 0 and saved["extensionNote"] is None
    assert saved["book"]["title"] == book["title"] and saved["book"]["available"] == 7
    assert saved["recommendation"]["action"] == "BUY_BY"
    assert not saved["recommendation"]["fulfillment"]["hasReservedOrder"]
    assert saved["recommendation"]["latestBuy"] == (deadline - timedelta(days=5)).isoformat()
    assert assert_reference_date(test, rec_path, student)["action"] == "BUY_BY"
    assert plan(test, rec_path + "?referenceDate=1900-01-01", student)["referenceDate"] != "1900-01-01"
    assert plan(test, PLANS, student)[0]["id"] == saved["id"]
    assert test.call(f"{PLANS}?page=2&pageSize=1", session=student)[0] == {
        "data": [], "pagination": {"page": 2, "pageSize": 1, "total": 1}}
    assert test.call(PLANS, session=other)[0] == empty
    error(test, PLANS, 409, "PLAN_EXISTS", "POST", fields, student)
    error(test, path, 403, "FORBIDDEN", session=staff)
    missing = error(test, f"{PLANS}/999999", 404, "NOT_FOUND", session=other)
    for method, route, body in (("GET", path, None), ("GET", rec_path, None), ("PATCH", path, {"studyDays": 1}),
                                ("DELETE", path, None)):
        assert error(test, route, 404, "NOT_FOUND", method, body, other) == missing
    error(test, path, 403, "CSRF_REJECTED", "PATCH", {"studyDays": 1}, student, csrf=False)
    error(test, path, 403, "CSRF_REJECTED", "DELETE", session=student, csrf=False)
    error(test, path, 400, "BAD_REQUEST", "DELETE", {"bookId": book_id}, student)
    error(test, path, 422, "VALIDATION_ERROR", "PATCH", {"bookId": book_id}, student)
    error(test, path, 422, "VALIDATION_ERROR", "PATCH", {}, student)

    edit = {"confirmedExtensionDays": 2, "extensionNote": "  Instructor confirmed  ", "studyDays": 6}
    for _ in range(2):
        updated = test.call(path, 200, "PATCH", edit, student)[0]["data"]
        assert updated["deadlineDate"] == deadline.isoformat() and updated["extensionNote"] == "Instructor confirmed"
        assert updated["recommendation"]["confirmedExtensionDays"] == 2
        assert updated["recommendation"]["effectiveDeadline"] == (deadline + timedelta(days=2)).isoformat()
        assert updated["recommendation"]["latestBuy"] == (deadline - timedelta(days=4)).isoformat()
    assert test.sql("SELECT student_id, book_id, confirmed_extension_days FROM study_plans") == [(student_id, book_id, 2)]

    test.sql("CREATE TRIGGER reject_plan_update BEFORE UPDATE ON study_plans "
             "BEGIN SELECT RAISE(ABORT, 'isolated rollback'); END")
    error(test, path, 500, "INTERNAL_ERROR", "PATCH", {"studyDays": 9}, student)
    assert plan(test, path, student)["studyDays"] == 6
    test.sql("DROP TRIGGER reject_plan_update")
    overdue = test.call(path, 200, "PATCH", {"deadlineDate": "2028-02-29", "studyDays": 10000,
                                         "extensionNote": None}, student)[0]["data"]
    assert overdue["extensionNote"] is None and overdue["deadlineDate"] == "2028-02-29"
    assert overdue["recommendation"]["action"] == "BUY_NOW"
    assert overdue["recommendation"]["warnings"] == ["INSUFFICIENT_STUDY_TIME"]
    test.call(path, 200, "PATCH", {"deadlineDate": deadline.isoformat(), "studyDays": 6}, student)

    # Model an existing reservation and order history in this fixture only.
    test.sql("UPDATE books SET reserved_stock = 7 WHERE id = ?", (book_id,))
    test.sql("INSERT INTO orders(id, order_ref, student_id, status, total_centavos, payment_method, payment_status, "
             "created_at, updated_at) VALUES (1, 'PLAN-FIXTURE', ?, 'CONFIRMED', 7000, 'PAY_ON_PICKUP', 'UNPAID', 'test', 'test')",
             (student_id,))
    test.sql("INSERT INTO order_items(order_id, book_id, title_snapshot, author_snapshot, unit_price_centavos, quantity) "
             "VALUES (1, ?, 'Snapshot', 'Fictional author', 1000, 7)", (book_id,))
    staff_path = f"/api/provider/books/{book_id}"
    unavailable = plan(test, rec_path, student)
    assert unavailable["availableStock"] == 0 and unavailable["action"] == "USE_ALTERNATIVE"
    estimate = (deadline - timedelta(days=6)).isoformat()
    test.call(staff_path + "/restock", 200, "PATCH", {"restockDate": estimate}, staff)
    waiting = plan(test, rec_path, student)
    assert waiting["action"] == "WAIT_FOR_RESTOCK" and waiting["restockDate"] == estimate
    assert waiting["warnings"] == ["RESTOCK_ESTIMATE"]
    test.call(staff_path + "/stock", 200, "POST", {"stockOnHand": 8, "reason": "Isolated recount"}, staff)
    replenished = plan(test, rec_path, student)
    assert replenished["availableStock"] == 1 and replenished["action"] == "BUY_BY"
    test.call(staff_path + "/archive", 200, "POST", {"reason": "Isolated archive check"}, staff)
    archived = plan(test, path, student)
    assert archived["book"]["archived"] and archived["recommendation"]["action"] == "USE_ALTERNATIVE"
    assert archived["recommendation"]["reasonCode"] == "BOOK_ARCHIVED" and archived["recommendation"]["archived"]
    assert plan(test, PLANS, student)[0]["id"] == saved["id"]
    assert test.read(book_id, student)["stockStatus"] == "archived"
    error(test, PLANS, 404, "NOT_FOUND", "POST", fields, other)
    assert test.sql("SELECT reserved_stock FROM books WHERE id = ?", (book_id,)) == [(7,)]
    test.call(staff_path + "/restore", 200, "POST", session=staff)
    assert plan(test, rec_path, student)["action"] == "BUY_BY"
    second = test.call(PLANS, 201, "POST", {**fields, "deadlineDate": "1900-01-01"}, other)[0]["data"]
    assert test.sql("SELECT student_id, book_id FROM study_plans ORDER BY id") == [(student_id, book_id), (other_id, book_id)]
    return path, second["id"]


def main():
    with TemporaryDirectory(prefix="study-plan-api-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]
        database = workdir / "isolated.sqlite3"
        test = CatalogTest(port, database)
        with server(database, port, workdir):
            owner, _ = test.account("owner", "owner")
            student, student_id = test.account("student")
            other, other_id = test.account("other")
            book = test.add(owner, {"title": "Isolated Plans Book", "author": "Fictional author",
                                    "priceCentavos": 1000, "stockOnHand": 7})[0]["data"]
            path, other_plan_id = check_plan(test, book, owner, student, student_id, other, other_id)
            saved_inputs = test.sql("SELECT * FROM study_plans ORDER BY id")
            users = test.sql("SELECT id, role, active FROM users ORDER BY id")
            catalog = test.sql("SELECT * FROM books")
            history = test.sql("SELECT * FROM inventory_history ORDER BY id")
            print("Study plan validation, ownership, editing, rollback, current inventory and archive handling passed")
        with server(database, port, workdir):
            assert test.sql("SELECT * FROM study_plans ORDER BY id") == saved_inputs
            assert test.sql("PRAGMA user_version") == [(3,)]
            assert assert_reference_date(test, path + "/recommendation", student)["action"] == "BUY_BY"
            remove_plan(test, path, student)
            error(test, path, 404, "NOT_FOUND", session=student)
            error(test, path, 404, "NOT_FOUND", "DELETE", session=student)
            assert plan(test, PLANS, student) == []
            assert plan(test, f"{PLANS}/{other_plan_id}", other)["id"] == other_plan_id
            assert test.sql("SELECT id, role, active FROM users ORDER BY id") == users
            assert test.sql("SELECT * FROM books") == catalog
            assert test.sql("SELECT * FROM inventory_history ORDER BY id") == history
            assert test.sql("SELECT status FROM orders") == [("CONFIRMED",)]
            assert test.sql("SELECT unit_price_centavos FROM order_items") == [(1000,)]
            assert test.sql("PRAGMA foreign_key_check") == []
            print("Study plan restart and removal preserved other students, catalog, inventory history and orders")


if __name__ == "__main__":
    main()
