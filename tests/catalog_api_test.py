"""Verify the live catalog API and inspect only the isolated test database."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
from pathlib import Path
import socket
import sqlite3
from tempfile import TemporaryDirectory
from urllib.parse import urlencode

from auth_api_test import PASSWORD, student
from server_test import request, server


class CatalogTest:
    def __init__(self, port, database):
        self.port = port
        self.database = database
        self.origin = f"http://127.0.0.1:{port}"

    def call(self, path, status=200, method="GET", payload=None, session=None, csrf=True, origin=True, raw=None):
        headers = {}
        if method != "GET" and origin:
            headers["Origin"] = self.origin
        if session:
            headers["Cookie"] = session[0]
            if method != "GET" and csrf:
                headers["X-CSRF-Token"] = session[1]
        if payload is not None:
            raw = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        if raw is not None:
            headers["Content-Type"] = "application/json"
        code, response_headers, body = request(self.port, path, method, raw, headers)
        assert code == status, (method, path, status, code)
        assert response_headers["Content-Type"].startswith("application/json")
        assert response_headers["Cache-Control"] == "no-store"
        text = body.decode("utf-8")
        assert PASSWORD not in text
        if session:
            assert session[0].split("=", 1)[1] not in text and session[1] not in text
        return json.loads(text), response_headers

    def sql(self, statement, parameters=()):
        with closing(sqlite3.connect(self.database)) as db, db:
            db.execute("PRAGMA foreign_keys = ON")
            return db.execute(statement, parameters).fetchall()

    def account(self, label, role="student"):
        email = f"{label}@example.test"
        self.call("/api/auth/register", 201, "POST", student(email, f"CAT-{label}"))
        if role != "student":
            self.sql("UPDATE users SET role = ? WHERE email = ?", (role, email))
        result, headers = self.call("/api/auth/login", 200, "POST", {"email": email, "password": PASSWORD})
        assert result["data"]["account"]["role"] == role
        return (headers["Set-Cookie"].split(";", 1)[0], result["data"]["csrfToken"]), result["data"]["account"]["id"]

    def listing(self, session, **query):
        path = "/api/books?" + urlencode(query) if query else "/api/books"
        return self.call(path, session=session)[0]

    def read(self, book_id, session):
        return self.call(f"/api/books/{book_id}", session=session)[0]["data"]

    def add(self, session, fields, **options):
        return self.call("/api/provider/books", 201, "POST", {**fields, **options}, session)


def check_catalog(test, owner, provider, learner):
    fields = {"title": "  Atlas of 100%_ Ideas  ", "author": "Ada Example", "priceCentavos": 35001, "stockOnHand": 7}
    empty = {"data": [], "pagination": {"page": 1, "pageSize": 20, "total": 0}}
    assert test.listing(learner) == empty == test.listing(owner)
    assert test.call("/api/books?", session=learner)[0] == empty
    assert test.call("/api/books", 401)[0]["error"]["code"] == "AUTH_REQUIRED"
    assert test.call("/api/books/1", 401)[0]["error"]["code"] == "AUTH_REQUIRED"
    assert test.call("/api/provider/books", 401, "POST", fields)[0]["error"]["code"] == "AUTH_REQUIRED"
    assert test.call("/api/provider/books", 403, "POST", fields, learner)[0]["error"]["code"] == "FORBIDDEN"
    assert test.call("/api/provider/books", 403, "POST", fields, owner, csrf=False)[0]["error"]["code"] == "CSRF_REJECTED"
    assert test.call("/api/provider/books", 403, "POST", fields, owner, origin=False)[0]["error"]["code"] == "ORIGIN_REJECTED"

    for field in fields:
        missing = {key: val for key, val in fields.items() if key != field}
        error = test.call("/api/provider/books", 422, "POST", missing, owner)[0]["error"]
        assert field in error["fields"], field
    for invalid in ({"title": "  "}, {"title": "x" * 151}, {"author": "x" * 121}, {"author": None},
                    {"publisher": ["Invalid"]}, {"course": "x" * 121}, {"description": "x" * 401},
                    {"description": "Before\x00after"}, {"priceCentavos": 3.50}, {"priceCentavos": 35001.0},
                    {"priceCentavos": "35001"}, {"priceCentavos": True}, {"priceCentavos": -1},
                    {"priceCentavos": 100_000_001}, {"priceCentavos": 2**64 + 1},
                    {"stockOnHand": 1_000_001}, {"stockOnHand": -1}, {"stockOnHand": 0.5},
                    {"reservedStock": 0}, {"available": 7}, {"coverUrl": "/uploads/example.png"},
                    {"coverPath": "../example.png"}, {"archived": True}, {"restockDate": "2026-02-29"}):
        test.call("/api/provider/books", 422, "POST", {**fields, **invalid}, owner)
    test.call("/api/provider/books", 400, "POST", session=owner, raw=b'{"title":"A","title":"B"}')
    test.call("/api/provider/books", 422, "POST", session=owner,
              raw=b'{"title":"A","author":"B","priceCentavos":1e2,"stockOnHand":0}')
    assert test.listing(learner) == empty
    assert test.sql("SELECT count(*) FROM inventory_history") == [(0,)]

    record, headers = test.add(owner, fields, publisher="Example Press", course="Example Program",
                               subject="Research", yearLevel="Year 1", description="Line one\r\nLine two",
                               restockDate="2028-02-29")
    first = record["data"]
    first_id = first["id"]
    assert headers["Location"] == f"/api/books/{first_id}"
    assert first["title"] == fields["title"].strip() and first["priceCentavos"] == 35001
    assert first["stockOnHand"] == first["available"] == 7 and first["reservedStock"] == 0
    assert first["stockStatus"] == "in-stock" and first["restockDate"] == "2028-02-29"
    assert first["description"] == "Line one\nLine two" and first["isbn"] is None and first["coverUrl"] is None
    assert first["createdAt"].endswith("Z") and first["createdAt"] == first["updatedAt"]
    second = test.add(provider, {"title": "atlas of 100%_ Ideas", "author": "B. Example", "priceCentavos": 35001,
                                "stockOnHand": 5}, course="Other Program", subject="Research")[0]["data"]
    third = test.add(provider, {"title": "Zeta", "author": "C. Example", "priceCentavos": 0, "stockOnHand": 0})[0]["data"]
    assert second["stockStatus"] == "low-stock" and third["stockStatus"] == "out-of-stock"
    assert test.read(first_id, provider) == first
    public = test.read(first_id, learner)
    assert public == {key: val for key, val in first.items() if key not in {"stockOnHand", "reservedStock", "archivedAt"}}
    assert test.sql("SELECT typeof(price_centavos), price_centavos FROM books WHERE id = ?", (first_id,)) == [("integer", 35001)]
    test.call("/api/books/12oops", 422, session=learner)
    test.call("/api/books/999999", 404, session=learner)
    wrong_method = test.call(f"/api/provider/books/{first_id}/restock", 405, session=provider)[1]
    assert wrong_method["Allow"] == "PATCH, OPTIONS"

    def ids(**query):
        return [record["id"] for record in test.listing(learner, **query)["data"]]

    second_id, third_id = second["id"], third["id"]
    assert ids() == [first_id, second_id, third_id]
    assert ids(q="aDA ex") == ids(course="example program", yearLevel="Year 1") == [first_id]
    assert ids(q="research") == ids(subject="research") == ids(q="%_") == [first_id, second_id]
    assert test.listing(learner, q="%%%") == empty == test.listing(learner, q="' OR 1=1 --")
    assert ids(availability="in-stock") == [first_id, second_id]
    assert ids(availability="low-stock") == [second_id] and ids(availability="out-of-stock") == [third_id]
    assert ids(sort="newest") == [third_id, second_id, first_id]
    test.sql("UPDATE books SET created_at = ? WHERE id = ?", ("2025-01-01T00:00:00.500Z", first_id))
    test.sql("UPDATE books SET created_at = ? WHERE id = ?", ("2025-01-01T00:00:00Z", second_id))
    assert ids(sort="newest") == [third_id, first_id, second_id]
    assert ids(sort="price-asc") == [third_id, first_id, second_id]
    assert ids(sort="price-desc") == [first_id, second_id, third_id]
    assert test.listing(learner, page=2, pageSize=1)["pagination"] == {"page": 2, "pageSize": 1, "total": 3}
    assert ids(page=2, pageSize=1) == [second_id] and ids(page=100, pageSize=1) == []
    for query in ("page=0", "page=99999999999999999999", "pageSize=101", "sort=unknown",
                  "availability=unknown", "q=a&q=b", "unknown=1", "q=literal%00text", "q=incomplete%2"):
        test.call(f"/api/books?{query}", 422, session=learner)
    return first_id


def check_inventory(test, book_id, owner, owner_id, provider, provider_id, learner, learner_id, other, other_id):
    path = f"/api/provider/books/{book_id}"
    for method, suffix, fields in (("PATCH", "", {"priceCentavos": 1}), ("POST", "/stock", {"stockOnHand": 1, "reason": "Count"}),
                                   ("PATCH", "/restock", {"restockDate": None}), ("POST", "/archive", {"reason": "Review"}),
                                   ("POST", "/restore", None)):
        test.call(path + suffix, 403, method, fields, learner)
    for fields in ({}, {"title": None}, {"priceCentavos": 2**64}, {"stockOnHand": 10}, {"reservedStock": 0},
                   {"available": 10}, {"restockDate": None}):
        test.call(path, 422, "PATCH", fields, provider)
    test.call("/api/books?archived=all", 403, session=learner)
    for fields in ({"stockOnHand": 10}, {"stockOnHand": 10, "reason": " "}, {"stockOnHand": -1, "reason": "Count"},
                   {"stockOnHand": 10, "reason": "Count", "reservedStock": 0},
                   {"stockOnHand": 10, "reason": "Count", "available": 10}):
        test.call(path + "/stock", 422, "POST", fields, provider)

    # Emulate an existing confirmation and study plan. Production Phase 6C has no reservation writes.
    test.sql("UPDATE books SET reserved_stock = 2, cover_path = '../private.png' WHERE id = ?", (book_id,))
    test.sql("INSERT INTO orders(id, order_ref, student_id, status, total_centavos, payment_method, payment_status, "
             "created_at, updated_at) VALUES (1, 'ISOLATED', ?, 'CONFIRMED', 70002, 'PAY_ON_PICKUP', 'UNPAID', 'test', 'test')",
             (learner_id,))
    test.sql("INSERT INTO order_items(order_id, book_id, title_snapshot, author_snapshot, unit_price_centavos, quantity) "
             "VALUES (1, ?, 'Historical title', 'Historical author', 35001, 2)", (book_id,))
    test.sql("INSERT INTO study_plans(student_id, book_id, deadline_date, study_days, created_at, updated_at) "
             "VALUES (?, ?, '2029-03-28', 4, 'test', 'test')", (other_id, book_id))
    assert test.read(book_id, learner)["coverUrl"] is None
    assert test.read(book_id, learner)["available"] == 5

    updated = test.call(path, 200, "PATCH", {"title": "Revised Atlas", "publisher": None, "priceCentavos": 100_000_000},
                        provider)[0]["data"]
    assert updated["publisher"] is None and updated["priceCentavos"] == 100_000_000
    assert test.sql("SELECT title_snapshot, author_snapshot, unit_price_centavos, quantity FROM order_items") == [
        ("Historical title", "Historical author", 35001, 2)]
    for invalid in ("1900-02-29", "2028-04-31", "2028-2-29", "2028-01-01T00:00:00Z", "0000-01-01", "", 15):
        test.call(path + "/restock", 422, "PATCH", {"restockDate": invalid}, provider)
    for date in ("2000-02-29", None):
        restock = test.call(path + "/restock", 200, "PATCH", {"restockDate": date}, provider)[0]["data"]
        assert restock["restockDate"] == date and restock["stockOnHand"] == 7 and restock["reservedStock"] == 2
    error = test.call(path + "/stock", 409, "POST", {"stockOnHand": 1, "reason": "Count"}, provider)[0]["error"]
    assert error["code"] == "STOCK_BELOW_RESERVED" and "stockOnHand" in error["fields"]

    archived = test.call(path + "/archive", 200, "POST", {"reason": "Edition review"}, owner)[0]["data"]
    assert archived["archivedAt"].endswith("Z") and archived["stockStatus"] == "archived" and archived["reservedStock"] == 2
    assert test.listing(learner, q="Revised")["data"] == [] and test.listing(owner, q="Revised")["data"] == []
    assert test.listing(provider, q="Revised", archived="archived")["data"] == [archived]
    assert test.listing(owner, archived="all")["pagination"]["total"] == 3
    assert test.read(book_id, learner)["archived"] and test.read(book_id, other)["archived"]
    unrelated, _ = test.account("unrelated")
    assert test.call(f"/api/books/{book_id}", 404, session=unrelated)[0] == test.call(
        "/api/books/999999", 404, session=unrelated)[0]
    test.sql("UPDATE books SET archived_at = '' WHERE id = ?", (book_id,))
    test.call(f"/api/books/{book_id}", 404, session=unrelated)
    assert test.sql("SELECT status, total_centavos FROM orders") == [("CONFIRMED", 70002)]
    assert test.sql("SELECT book_id FROM study_plans") == [(book_id,)]
    restored = test.call(path + "/restore", 200, "POST", session=provider)[0]["data"]
    assert not restored["archived"] and restored["archivedAt"] is None and restored["reservedStock"] == 2
    assert [entry["id"] for entry in test.listing(learner, q="Revised")["data"]] == [book_id]

    def adjust(count, status):
        return test.call(path + "/stock", status, "POST", {"stockOnHand": count, "reason": "Recount"}, provider)[0]

    with ThreadPoolExecutor(max_workers=3) as pool:
        valid = [pool.submit(adjust, count, 200) for count in (2, 1_000_000)]
        below = pool.submit(adjust, 0, 409)
        assert below.result()["error"]["code"] == "STOCK_BELOW_RESERVED"
        assert {job.result()["data"]["available"] for job in valid} == {0, 999998}
    saved = test.read(book_id, owner)
    history = test.sql("SELECT event_type, actor_user_id, stock_delta, reserved_delta, reason, details_json, created_at "
                       "FROM inventory_history WHERE book_id = ? ORDER BY id", (book_id,))
    assert [row[0] for row in history] == ["ADD", "PRICE_UPDATE", "ADJUST", "RESTOCK_UPDATE", "RESTOCK_UPDATE",
                                          "ARCHIVE", "RESTORE", "ADJUST", "ADJUST"]
    assert [row[1] for row in history] == [owner_id, provider_id, provider_id, provider_id, provider_id,
                                          owner_id, provider_id, provider_id, provider_id]
    assert all(row[3] == 0 and row[6].endswith("Z") for row in history)
    assert json.loads(history[1][5]) == {"oldPriceCentavos": 35001, "newPriceCentavos": 100_000_000}
    assert json.loads(history[2][5]) == {"kind": "metadata"} and history[5][4] == "Edition review"
    old, new = [json.loads(row[5]) for row in history[-2:]]
    assert old["oldStockOnHand"] == 7 and old["newStockOnHand"] == new["oldStockOnHand"]
    assert new["newStockOnHand"] == saved["stockOnHand"] == sum(row[2] for row in history)
    assert saved["reservedStock"] == 2 and all(row[4] == "Recount" for row in history[-2:])

    adjust(saved["stockOnHand"], 200)
    test.sql("CREATE TRIGGER catalog_test_audit_failure BEFORE INSERT ON inventory_history "
             "BEGIN SELECT RAISE(ABORT, 'isolated internal message'); END")
    error = adjust(10, 500)["error"]
    assert error["code"] == "INTERNAL_ERROR" and "isolated internal message" not in error["message"]
    assert test.read(book_id, owner) == saved
    assert test.sql("SELECT count(*) FROM inventory_history WHERE book_id = ?", (book_id,)) == [(len(history),)]
    test.sql("DROP TRIGGER catalog_test_audit_failure")
    test.sql("UPDATE users SET active = 0 WHERE id = ?", (provider_id,))
    test.call(f"/api/books/{book_id}", 401, session=provider)
    adjust(10, 401)
    assert test.read(book_id, owner) == saved
    return saved


def main():
    with TemporaryDirectory(prefix="catalog-api-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]
        path = workdir / "isolated.sqlite3"
        test = CatalogTest(port, path)
        with server(path, port, workdir):
            owner, owner_id = test.account("owner", "owner")
            provider, provider_id = test.account("provider", "provider")
            learner, learner_id = test.account("learner")
            other, other_id = test.account("planner")
            book_id = check_catalog(test, owner, provider, learner)
            print("Catalog access, field validation, creation, searching, filters, sorting and pagination passed")
            saved = check_inventory(test, book_id, owner, owner_id, provider, provider_id, learner, learner_id, other, other_id)
            print("Stock, prices, date handling, archiving, audit, concurrent adjustments and rollback passed")
        with server(path, port, workdir):
            assert test.read(book_id, owner) == saved
            assert test.sql("PRAGMA user_version") == [(4,)]
            assert test.sql("SELECT count(*) FROM books") == [(3,)]
            assert test.sql("SELECT count(*) FROM inventory_history") == [(11,)]
            assert test.sql("SELECT unit_price_centavos FROM order_items") == [(35001,)]
            assert test.sql("PRAGMA foreign_key_check") == []
        print("Catalog, audit and historical references persisted across restart")


if __name__ == "__main__":
    main()
