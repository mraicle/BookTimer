"""Test staff access, in-app notification delivery, directory and reports on loopback."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
from urllib.parse import urlencode

from auth_api_test import PASSWORD, student as student_fixture
from catalog_api_test import CatalogTest
from order_api_test import (ORDERS, book, checkout, day_in_manila, detail, free_port, item, parallel, pickup_at,
                            schedule, stock, submission, transition)
from server_test import assert_empty, request, server


INVITATIONS = "/api/owner/staff/invitations"
STAFF = "/api/owner/staff"
ACTIVATE = "/api/auth/staff/activate"
PREFS = "/api/profile/notification-preferences"
FEED = "/api/notifications"


def call(test, path, session=None, method="GET", fields=None, status=200, **options):
    return test.call(path, status, method, fields, session, **options)[0]


def login(test, email):
    account, headers = test.call("/api/auth/login", 200, "POST", {"email": email, "password": PASSWORD})
    return (headers["Set-Cookie"].split(";", 1)[0], account["data"]["csrfToken"]), account["data"]["account"]["id"]


def invite(test, owner, email):
    result = call(test, INVITATIONS, owner, "POST", {"email": email}, 201)["data"]
    secret = result["secret"]
    assert len(secret) == 64 and all(char in "0123456789abcdef" for char in secret)
    assert result["invitation"]["role"] == "provider" and result["invitation"]["status"] == "PENDING"
    assert test.sql("SELECT length(secret_digest),secret_digest<>? FROM staff_invitations WHERE id=?",
                    (secret, result["invitation"]["id"])) == [(64, 1)]
    return result["invitation"], {"email": result["invitation"]["email"], "secret": secret,
                                  "password": PASSWORD, "fullName": "Fictional Activated Provider"}


def access(test, owner, account, action, status=200):
    return call(test, f"{STAFF}/{account}/access", owner, "POST", {"action": action, "reason": "Isolated review"}, status)


def check_staff(test, owner, owner_id, learner):
    call(test, STAFF, status=401)
    call(test, STAFF, learner, status=403)
    call(test, INVITATIONS, learner, "POST", {"email": "forbidden@example.test"}, 403)
    call(test, INVITATIONS, owner, "POST", {"email": "forbidden@example.test"}, 403, csrf=False)
    call(test, INVITATIONS, owner, "POST", {"email": "forbidden@example.test", "role": "owner"}, 422)
    call(test, INVITATIONS, owner, "POST", {"email": "learner@example.test"}, 409)
    assert access(test, owner, owner_id, "DISABLE", 409)["error"]["code"] == "LAST_ACTIVE_OWNER"
    assert access(test, owner, owner_id, "REVOKE", 409)["error"]["code"] == "LAST_ACTIVE_OWNER"

    row, payload = invite(test, owner, "  Provider@EXAMPLE.test ")
    assert row["email"] == "provider@example.test"
    age = datetime.fromisoformat(row["expiresAt"]) - datetime.fromisoformat(row["createdAt"])
    assert age == timedelta(hours=24)
    call(test, INVITATIONS, owner, "POST", {"email": payload["email"]}, 409)
    listed = call(test, INVITATIONS, owner)["data"]
    assert listed == [row]
    assert all(payload["secret"] not in repr(result) for result in (listed, call(test, STAFF + "/audit", owner)))
    call(test, ACTIVATE, method="POST", fields=payload, status=403, origin=False)
    call(test, ACTIVATE, method="POST", fields={**payload, "email": "wrong@example.test"}, status=400)
    call(test, ACTIVATE, method="POST", fields={**payload, "password": "short"}, status=422)
    assert call(test, ACTIVATE, method="POST", fields=payload, status=201)["data"]["account"]["role"] == "provider"
    call(test, ACTIVATE, method="POST", fields=payload, status=400)
    provider, provider_id = login(test, payload["email"])
    assert call(test, INVITATIONS + "?status=ACCEPTED", owner)["data"][0]["acceptedUserId"] == provider_id
    call(test, STAFF, provider, status=403)
    call(test, INVITATIONS, provider, status=403)
    call(test, STAFF + "/audit", provider, status=403)

    assert access(test, owner, provider_id, "DISABLE")["data"]["status"] == "DISABLED"
    call(test, "/api/provider/orders", provider, status=401)
    call(test, "/api/auth/login", method="POST", fields={"email": payload["email"], "password": PASSWORD}, status=401)
    assert access(test, owner, provider_id, "RESTORE")["data"]["status"] == "ACTIVE"
    call(test, "/api/provider/orders", provider, status=401)
    restored, _ = login(test, payload["email"])
    assert {"STAFF_ACTIVATED", "STAFF_DISABLED", "STAFF_RESTORED"} <= types(test, restored)
    assert access(test, owner, provider_id, "REVOKE")["data"]["status"] == "REVOKED"
    call(test, "/api/provider/orders", restored, status=401)
    access(test, owner, provider_id, "RESTORE", 409)
    call(test, INVITATIONS, owner, "POST", {"email": payload["email"]}, 409)
    assert test.sql("SELECT role,active FROM users WHERE id=?", (provider_id,)) == [("provider", 0)]

    revoked, secret = invite(test, owner, "revoked-invitation@example.test")
    call(test, INVITATIONS + f"/{revoked['id']}/revoke", owner, "POST", {"reason": "Isolated revocation"})
    call(test, ACTIVATE, method="POST", fields=secret, status=400)
    expired, secret = invite(test, owner, "expired-invitation@example.test")
    test.sql("UPDATE staff_invitations SET created_at=1,expires_at=2 WHERE id=?", (expired["id"],))
    call(test, ACTIVATE, method="POST", fields=secret, status=400)
    assert call(test, INVITATIONS + "?status=EXPIRED", owner)["data"][0]["id"] == expired["id"]
    invite(test, owner, secret["email"])
    late_student, secret = invite(test, owner, "registered-later@example.test")
    call(test, "/api/auth/register", method="POST",
         fields=student_fixture(secret["email"], "LATE-REGISTRATION"), status=201)
    call(test, ACTIVATE, method="POST", fields=secret, status=400)
    assert test.sql("SELECT role FROM users WHERE email=?", (secret["email"],)) == [("student",)]

    race_invite, credentials = invite(test, owner, "provider-race@example.test")
    test.sql("CREATE TRIGGER isolated_staff_failure BEFORE INSERT ON staff_access_history WHEN "
             "NEW.action='INVITATION_ACCEPTED' BEGIN SELECT RAISE(ABORT,'isolated activation failure'); END")
    call(test, ACTIVATE, method="POST", fields=credentials, status=500)
    assert test.sql("SELECT accepted_at FROM staff_invitations WHERE id=?", (race_invite["id"],)) == [(None,)]
    assert test.sql("SELECT count(*) FROM users WHERE email=?", (credentials["email"],)) == [(0,)]
    test.sql("DROP TRIGGER isolated_staff_failure")

    def activate():
        code, _, _ = request(test.port, ACTIVATE, "POST", json.dumps(credentials).encode(),
                             {"Origin": test.origin, "Content-Type": "application/json"})
        return code

    with ThreadPoolExecutor(max_workers=2) as workers:
        codes = list(workers.map(lambda _: activate(), range(2)))
    assert sorted(codes)[0] == 201 and sorted(codes)[1] in (400, 429), codes
    call(test, ACTIVATE, method="POST", fields=credentials, status=400)
    new_provider, new_provider_id = login(test, credentials["email"])
    assert test.sql("SELECT count(*) FROM staff_invitations WHERE accepted_user_id=?", (new_provider_id,)) == [(1,)]
    audit = call(test, STAFF + "/audit", owner)["data"]
    assert {"INVITED", "INVITATION_REVOKED", "INVITATION_ACCEPTED", "DISABLED", "RESTORED", "REVOKED"} <= {
        entry["action"] for entry in audit}
    assert "staff-invite" not in repr(audit) and credentials["secret"] not in repr(audit)
    return new_provider


def notifications(test, who, query=""):
    return call(test, FEED + query, who)["data"]


def types(test, who, order=None):
    return {notice["type"] for notice in notifications(test, who) if order is None or notice["orderId"] == order}


def mark(test, who, endpoint, status):
    code, _, body = request(test.port, FEED + endpoint, "POST", headers={
        "Cookie": who[0], "Origin": test.origin, "X-CSRF-Token": who[1]})
    assert code == status
    if status == 204:
        assert not body


def check_order_notices(test, owner, provider, learner, other):
    assert call(test, PREFS, learner)["data"] == {"restockAlerts": False, "inventoryAlerts": True}
    call(test, PREFS, learner, "PATCH", {"essential": False}, 422)
    call(test, PREFS, learner, "PATCH", {"restockAlerts": "true"}, 422)
    call(test, PREFS, learner, "PATCH", {"restockAlerts": True}, 403, csrf=False)
    call(test, PREFS, learner, "PATCH", {"restockAlerts": True})
    call(test, PREFS, provider, "PATCH", {"inventoryAlerts": False})

    b = book(test, owner, "Notification fixture", stock=7)
    for who in (learner, other):
        call(test, "/api/study-plans", who, "POST", {"bookId": b, "deadlineDate": day_in_manila(12).isoformat(),
                                                   "studyDays": 2}, 201)
    test.call(f"/api/provider/books/{b}/restock", 200, "PATCH", {"restockDate": day_in_manila(2).isoformat()}, owner)
    assert "BOOK_RESTOCKED" not in types(test, learner)
    for count in (5, 4, 0, 0, 7):
        test.call(f"/api/provider/books/{b}/stock", 200, "POST", {"stockOnHand": count, "reason": "Fixture"}, owner)
    assert [n["type"] for n in notifications(test, owner) if n["bookId"] == b].count("LOW_STOCK") == 1
    assert [n["type"] for n in notifications(test, owner) if n["bookId"] == b].count("OUT_OF_STOCK") == 1
    assert not {"LOW_STOCK", "OUT_OF_STOCK"} & types(test, provider)
    assert [n["type"] for n in notifications(test, learner) if n["bookId"] == b].count("BOOK_RESTOCKED") == 1
    assert "BOOK_RESTOCKED" not in types(test, other)

    payload = submission("notice-order", item(b))
    order_id = checkout(test, learner, payload)["id"]
    assert checkout(test, learner, payload, 200)["id"] == order_id
    for staff in (owner, provider):
        assert [n["type"] for n in notifications(test, staff) if n["orderId"] == order_id] == ["ORDER_SUBMITTED"]
    test.sql("CREATE TRIGGER isolated_notice_failure BEFORE INSERT ON notifications WHEN "
             "NEW.type='ORDER_CONFIRMED' BEGIN SELECT RAISE(ABORT,'isolated notification rollback'); END")
    transition(test, order_id, owner, "PENDING", "CONFIRMED", 500)
    assert stock(test, b) == [(7,0)] and detail(test, learner, order_id)["status"] == "PENDING"
    assert "ORDER_CONFIRMED" not in types(test, learner, order_id)
    test.sql("DROP TRIGGER isolated_notice_failure")
    transition(test, order_id, owner, "PENDING", "CONFIRMED")
    transition(test, order_id, owner, "PENDING", "CONFIRMED", 409)
    transition(test, order_id, owner, "CONFIRMED", "PREPARING")
    first = pickup_at(day_in_manila(2))
    second = pickup_at(day_in_manila(3))
    schedule(test, owner, order_id, first)
    schedule(test, owner, order_id, second)
    schedule(test, owner, order_id, second)
    transition(test, order_id, owner, "PREPARING", "READY_FOR_PICKUP")
    transition(test, order_id, owner, "READY_FOR_PICKUP", "COMPLETED")
    notice_types = [n["type"] for n in notifications(test, learner) if n["orderId"] == order_id]
    assert notice_types == ["ORDER_COMPLETED", "ORDER_READY", "PICKUP_UPDATED", "PICKUP_ASSIGNED", "ORDER_PREPARING", "ORDER_CONFIRMED"]
    assert not types(test, other, order_id)

    rejected = checkout(test, learner, submission("notice-reject", item(b)))["id"]
    transition(test, rejected, owner, "PENDING", "REJECTED", reason="Fixture")
    assert types(test, learner, rejected) == {"ORDER_REJECTED"}
    cancelled = checkout(test, learner, submission("notice-staff-cancel", item(b)))["id"]
    transition(test, cancelled, owner, "PENDING", "CANCELLED", reason="Fixture")
    assert types(test, learner, cancelled) == {"ORDER_CANCELLED"}
    student_cancel = checkout(test, learner, submission("notice-student-cancel", item(b)))["id"]
    call(test, f"{ORDERS}/{student_cancel}/cancel", learner, "POST")
    assert types(test, provider, student_cancel) == {"ORDER_CANCELLED", "ORDER_SUBMITTED"}
    assert not types(test, learner, student_cancel)

    missed = checkout(test, learner, submission("notice-missed", item(b)))["id"]
    transition(test, missed, owner, "PENDING", "CONFIRMED")
    schedule(test, owner, missed, first)
    past = (datetime.now(timezone.utc) - timedelta(hours=1)).strftime("%Y-%m-%dT%H:%M:%SZ")
    test.sql("UPDATE pickups SET scheduled_at=? WHERE order_id=?", (past, missed))
    with ThreadPoolExecutor(max_workers=2) as workers:
        list(workers.map(lambda who: notifications(test, who), (learner, provider)))
    assert [n["type"] for n in notifications(test, learner) if n["orderId"] == missed].count("PICKUP_MISSED") == 1
    assert "PICKUP_MISSED" in types(test, owner, missed) and "PICKUP_MISSED" in types(test, provider, missed)
    assert "PICKUP_MISSED" not in types(test, other, missed)
    assert detail(test, learner, missed)["status"] == "CONFIRMED" and stock(test, b) == [(6,1)]

    newest = notifications(test, learner)[0]["id"]
    mark(test, other, f"/{newest}/read", 404)
    before = call(test, FEED + "/unread-count", learner)["data"]["unreadCount"]
    mark(test, learner, f"/{newest}/read", 204)
    mark(test, learner, f"/{newest}/read", 204)
    filtered = call(test, FEED + "?unread=true&pageSize=1", learner)
    assert len(filtered["data"]) == 1 and filtered["unreadCount"] == filtered["pagination"]["total"] == before - 1
    mark(test, learner, "/read-all", 204)
    assert call(test, FEED + "/unread-count", learner)["data"]["unreadCount"] == 0
    schedule(test, owner, missed, second)
    test.sql("UPDATE pickups SET scheduled_at=? WHERE order_id=?", (past, missed))
    return order_id, missed


def check_directory(test, owner, provider, learner, learner_id, order):
    call(test, "/api/provider/students", learner, status=403)
    call(test, f"/api/provider/students/{learner_id}/orders", learner, status=403)
    matches = call(test, "/api/provider/students?" + urlencode({
        "q": "CAT-learner", "course": "example program", "yearLevel": "year 1", "pageSize": 1}), provider)
    assert matches["pagination"]["total"] == 1 and matches["data"][0]["id"] == learner_id
    profile = call(test, f"/api/provider/students/{learner_id}", owner)["data"]
    assert set(profile) == {"id", "studentId", "fullName", "course", "yearLevel", "section", "active"}
    eligible = call(test, f"/api/provider/students/{learner_id}/orders?status=COMPLETED", provider)["data"]
    assert {row["id"] for row in eligible} == {order}
    assert call(test, "/api/provider/students?q=missing-student", owner)["data"] == []
    call(test, "/api/provider/students/999999/orders", owner, status=404)
    call(test, "/api/provider/reports", learner, status=403)
    call(test, "/api/provider/reports?from=2099-02-29", provider, status=422)
    call(test, "/api/provider/reports?from=2028-04-01&to=2028-03-31", provider, status=422)
    result = call(test, "/api/provider/reports", provider)["data"]
    assert result["period"]["realizedRevenueCentavos"] == 1000 and result["period"]["paidOrders"] == 1
    assert result["period"]["cancelledOrders"] == 2 and result["period"]["rejectedOrders"] == 1
    assert result["popularBooks"][0]["quantitySold"] == 1
    assert call(test, "/api/provider/dashboard", owner)["data"]["today"]["completedOrders"] == 1


def report_migration(workdir):
    path = workdir / "schema-v3.sqlite3"
    migrations = Path(__file__).resolve().parents[1] / "database/migrations"
    with closing(sqlite3.connect(path)) as db, db:
        for name in ("001_initial.sql", "002_auth.sql", "003_orders.sql"):
            db.executescript((migrations / name).read_text(encoding="utf-8"))
        db.executescript("""
        PRAGMA application_id=0x424B544D;
        PRAGMA user_version=3;
        INSERT INTO users(id,role,student_id,email,full_name,course,year_level,section,password_hash,active,created_at,updated_at)
        VALUES (1,'student','HIST','historical@example.test','Historical student','Course','Year','A','fixture',1,'test','test');
        INSERT INTO notifications(user_id,type,title,message,created_at)
        VALUES(1,'LEGACY','Prior notice','Original text','2027-01-01T00:00:00Z');
        INSERT INTO books(id,title,author,price_centavos,stock_on_hand,reserved_stock,created_at,updated_at)
        VALUES(1,'Historical title','Fictional author',1000,5,1,'test','test');
        INSERT INTO orders(id,order_ref,student_id,status,total_centavos,payment_method,payment_status,
                           created_at,updated_at,completed_at,paid_at)
        VALUES
          (1,'LEGACY',1,'COMPLETED',12345,'PAY_ON_PICKUP','PAID','2026-12-31T15:59:59Z','test','2026-12-31T16:00:00Z','2026-12-31T16:00:00Z'),
          (2,'RECEIPT',1,'COMPLETED',9999,'PAY_ON_PICKUP','PAID','2026-12-31T16:01:00Z','test','2027-01-01T12:00:00Z','2027-01-01T12:00:00Z'),
          (3,'PENDING-FIXTURE',1,'PENDING',5000,'PAY_ON_PICKUP','UNPAID','2027-01-01T01:00:00Z','test',NULL,NULL),
          (4,'EARLIER',1,'COMPLETED',250,'PAY_ON_PICKUP','PAID','2026-12-31T15:50:00Z','test','2026-12-31T15:59:59Z','2026-12-31T15:59:59Z'),
          (5,'CANCELLED-FIXTURE',1,'CANCELLED',10,'PAY_ON_PICKUP','NOT_DUE','2026-12-31T15:50:00Z','test',NULL,NULL);
        INSERT INTO order_payments(order_id,actor_user_id,amount_centavos,paid_at)
        VALUES(2,1,2222,'2027-01-01T12:00:00Z');
        INSERT INTO order_items(order_id,book_id,title_snapshot,author_snapshot,unit_price_centavos,quantity)
        VALUES (1,1,'Title','Author',12345,1),(2,1,'Title','Author',3333,3),(3,1,'Title','Author',1000,5),
               (4,1,'Title','Author',250,1);
        INSERT INTO order_history(order_id,actor_user_id,event_type,to_status,created_at)
        VALUES (5,1,'STATUS_CHANGED','CANCELLED','2027-01-01T01:00:00Z');
        """)
    port = free_port()
    test = CatalogTest(port, path)
    with server(path, port, workdir):
        assert test.sql("PRAGMA user_version") == [(4,)]
        assert test.sql("SELECT id,stock_on_hand,reserved_stock FROM books") == [(1, 5, 1)]
        assert test.sql("SELECT type,message,event_key FROM notifications") == [("LEGACY", "Original text", None)]
        owner, _ = test.account("report-owner", "owner")
        target = "/api/provider/reports?from=2027-01-01&to=2027-01-01"
        data = call(test, target, owner)["data"]
        assert data["period"] == {"realizedRevenueCentavos":14567,"paidOrders":2,"legacyPaidOrders":1,
            "newOrders":2,"completedOrders":2,"cancelledOrders":1,"rejectedOrders":0}
        assert data["popularBooks"] == [{"bookId":1,"title":"Historical title","quantitySold":4,"archived":False}]
        assert data["current"]["pendingOrders"] == 1 and data["current"]["availableStock"] == 4
        assert call(test, "/api/provider/reports?from=2026-12-31&to=2026-12-31", owner)["data"]["period"]["realizedRevenueCentavos"] == 250
        assert call(test, "/api/provider/reports?from=2020-01-01&to=2020-01-01", owner)["data"]["period"]["realizedRevenueCentavos"] == 0
        assert test.sql("SELECT order_id,amount_centavos FROM order_payments") == [(2,2222)]
        assert test.sql("PRAGMA foreign_key_check") == []
    with server(path, port, workdir):
        assert call(test, target, owner)["data"] == data


def main():
    with TemporaryDirectory(prefix="management-api-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        path = workdir / "isolated.sqlite3"
        port = free_port()
        test = CatalogTest(port, path)
        with server(path, port, workdir):
            assert_empty(path)
            owner, owner_id = test.account("owner", "owner")
            learner, learner_id = test.account("learner")
            other, _ = test.account("other")
            provider = check_staff(test, owner, owner_id, learner)
            order, missed = check_order_notices(test, owner, provider, learner, other)
            check_directory(test, owner, provider, learner, learner_id, order)
            print("Staff invitations and access, notifications, directory and current reporting passed")
        with server(path, port, workdir):
            assert call(test, PREFS, learner)["data"]["restockAlerts"]
            notices = [row for row in notifications(test, learner) if row["orderId"] == missed and row["type"] == "PICKUP_MISSED"]
            assert len(notices) == 2 and sum(notice["read"] for notice in notices) == 1
            assert test.sql("SELECT count(*) FROM missed_pickup_events") == [(2,)]
            assert detail(test, learner, missed)["status"] == "CONFIRMED"
            extra_owner, extra_id = test.account("race-owner", "owner")
            result = parallel(test,
                (f"{STAFF}/{owner_id}/access", "POST", owner, {"action":"DISABLE","reason":"Isolated race"}),
                (f"{STAFF}/{extra_id}/access", "POST", extra_owner, {"action":"DISABLE","reason":"Isolated race"}))
            assert sorted(status for status, _ in result) == [200, 409]
            assert test.sql("SELECT count(*) FROM users WHERE role='owner' AND active=1") == [(1,)]
            assert test.sql("PRAGMA foreign_key_check") == []
        report_migration(workdir)
        print("Restart missed-pickup deduplication, last Owner concurrency, and historical payment compatibility passed")


if __name__ == "__main__":
    main()
