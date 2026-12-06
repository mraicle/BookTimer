"""BookTimer checkout, inventory, pickup and scheduling tests on isolated SQLite files."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import socket
import sqlite3
from tempfile import TemporaryDirectory
from urllib.parse import urlencode

from catalog_api_test import CatalogTest
from server_test import request, server


ORDERS = "/api/orders"
STAFF = "/api/provider/orders"
PICKUPS = "/api/provider/pickups"
MANILA = timezone(timedelta(hours=8))


def item(book, quantity=1, price=1000):
    return {"bookId": book, "quantity": quantity, "expectedUnitPriceCentavos": price}


def submission(key, *items):
    return {"idempotencyKey": f"isolated-checkout-{key}", "items": list(items)}


def book(test, owner, title, stock=5, price=1000):
    data, _ = test.add(owner, {"title": title, "author": "Fictional Author",
                               "stockOnHand": stock, "priceCentavos": price})
    return data["data"]["id"]


def transition_payload(before, after, reason=None):
    body = {"expectedStatus": before, "targetStatus": after}
    if reason is not None:
        body["reason"] = reason
    return body


def transition(test, order, actor, before, after, status=200, reason=None):
    result, _ = test.call(f"{STAFF}/{order}/transition", status, "POST", transition_payload(before, after, reason), actor)
    return result["data"] if status == 200 else result["error"]


def checkout(test, student, payload, status=201):
    result, headers = test.call(ORDERS, status, "POST", payload, student)
    if status >= 400:
        return result["error"]
    order = result["data"]
    assert headers["Location"] == f"{ORDERS}/{order['id']}"
    return order


def detail(test, actor, order):
    return test.call(f"{ORDERS}/{order}", session=actor)[0]["data"]


def stock(test, *ids):
    return [test.sql("SELECT stock_on_hand,reserved_stock FROM books WHERE id=?", (book_id,))[0] for book_id in ids]


def day_in_manila(days):
    return datetime.now(MANILA).date() + timedelta(days=days)


def pickup_at(day):
    return f"{day.isoformat()}T04:30:00Z"


def schedule(test, actor, order, when, location="Fictional counter", instructions=None, status=200):
    body = {"scheduledAt": when, "location": location, "instructions": instructions}
    result, _ = test.call(f"{STAFF}/{order}/pickup", status, "PUT", body, actor)
    return result["data"] if status == 200 else result["error"]


def parallel(test, *requests):
    def call(spec):
        path, method, session, payload = spec
        headers = {"Origin": test.origin, "Cookie": session[0], "X-CSRF-Token": session[1], "Content-Type": "application/json"}
        status, _, response = request(test.port, path, method, json.dumps(payload).encode(), headers)
        return status, json.loads(response)

    with ThreadPoolExecutor(max_workers=len(requests)) as workers:
        return list(workers.map(call, requests))


def check_checkout(test, owner, student, other):
    a = book(test, owner, "Algebra", stock=6, price=35001)
    b = book(test, owner, "Biology", stock=4, price=1250)
    c = book(test, owner, "Civics", stock=4, price=999)
    empty = {"data": [], "pagination": {"page": 1, "pageSize": 20, "total": 0}}
    assert test.call(ORDERS, session=student)[0] == empty
    assert test.call(STAFF, session=owner)[0] == empty
    original = submission("three-books", item(a, price=35001), item(b, 2, 1250), item(c, price=999))
    test.call(ORDERS, 401)
    test.call(ORDERS, 401, "POST", original)
    test.call(ORDERS, 403, "POST", original, owner)
    test.call(ORDERS, 403, "POST", original, student, origin=False)
    test.call(ORDERS, 403, "POST", original, student, csrf=False)
    test.call(STAFF, 403, session=student)
    test.call(PICKUPS, 403, session=student)
    for payload in (
        {}, {"items": [], "idempotencyKey": original["idempotencyKey"]},
        {**original, "idempotencyKey": "bad"},
        {**original, "totalCentavos": 1}, {**original, "status": "COMPLETED"}, {**original, "studentId": 1},
        submission("fraction", item(a, quantity=1.5)), submission("zero", item(a, quantity=0)),
        submission("negative", item(a, quantity=-1)), submission("quantity-limit", item(a, quantity=101)),
        submission("huge", item(a, quantity=2**70)), submission("duplicate", item(a), item(a)),
        submission("overflow-price", item(a, price=2**63)), submission("too-many", *(item(n) for n in range(1, 52))),
    ):
        test.call(ORDERS, 422, "POST", payload, student)
    test.call(ORDERS + "/quote", 400, "POST", session=student,
              raw=b'{"items":[{"bookId":1,"quantity":1,"quantity":2}]}')
    assert checkout(test, student, submission("missing", item(99999)), 404)["code"] == "BOOK_NOT_FOUND"
    assert checkout(test, student, submission("out-of-stock", item(a, 7)), 409)["code"] == "OUT_OF_STOCK"
    test.call(f"/api/provider/books/{c}/archive", 200, "POST", {"reason": "Isolated availability test"}, owner)
    assert checkout(test, student, original, 409)["code"] == "BOOK_ARCHIVED"
    test.call(f"/api/provider/books/{c}/restore", 200, "POST", session=owner)
    assert test.sql("SELECT count(*) FROM orders") == [(0,)]
    quote_request = {"items": [{"bookId": i["bookId"], "quantity": i["quantity"]} for i in original["items"]]}
    quote = test.call(ORDERS + "/quote", 200, "POST", quote_request, student)[0]["data"]
    assert quote["totalCentavos"] == 38500 and quote["paymentMethod"] == "PAY_ON_PICKUP"
    assert [i["lineTotalCentavos"] for i in quote["items"]] == [35001, 2500, 999]

    test.call(f"/api/provider/books/{b}", 200, "PATCH", {"priceCentavos": 1251}, owner)
    changed = checkout(test, student, original, 409)
    assert changed["code"] == "PRICE_CHANGED" and changed["quote"]["totalCentavos"] == 38502
    assert [line["unitPriceCentavos"] for line in changed["quote"]["items"]] == [35001, 1251, 999]
    assert test.sql("SELECT count(*) FROM order_submissions") == [(0,)]
    accepted = submission("three-books", item(a, price=35001), item(b, 2, 1251), item(c, price=999))
    test.sql(f"CREATE TRIGGER test_order_line_failure BEFORE INSERT ON order_items WHEN NEW.book_id={b} "
             "BEGIN SELECT RAISE(ABORT,'isolated order rollback'); END")
    assert checkout(test, student, accepted, 500)["code"] == "INTERNAL_ERROR"
    assert test.sql("SELECT count(*) FROM orders") == test.sql("SELECT count(*) FROM order_submissions") == [(0,)]
    test.sql("DROP TRIGGER test_order_line_failure")
    results = parallel(test, (ORDERS, "POST", student, accepted), (ORDERS, "POST", student, accepted))
    assert sorted(status for status, _ in results) == [200, 201]
    first, duplicate = (body["data"] for _, body in results)
    assert first["id"] == duplicate["id"]
    assert first["status"] == "PENDING" and first["totalCentavos"] == first["amountDueCentavos"] == 38502
    assert first["amountPaidCentavos"] == 0 and not first["pickup"] and len(first["history"]) == 1
    assert stock(test, a, b, c) == [(6, 0), (4, 0), (4, 0)]
    assert test.sql("SELECT count(*) FROM orders") == [(1,)]
    changed_quantity = {**accepted, "items": [item(a, 2, 35001), *accepted["items"][1:]]}
    assert checkout(test, student, changed_quantity, 409)["code"] == "IDEMPOTENCY_CONFLICT"
    reordered = {**accepted, "items": list(reversed(accepted["items"]))}
    assert checkout(test, student, reordered, 200)["id"] == first["id"]
    test.call(f"{ORDERS}/{first['id']}", 404, session=other)
    test.call(f"{ORDERS}/{first['id']}/cancel", 404, "POST", {}, other)
    test.call(f"{STAFF}/{first['id']}/transition", 403, "POST", transition_payload("PENDING", "CONFIRMED"), student)
    test.call(f"{STAFF}/{first['id']}/transition", 403, "POST", transition_payload("PENDING", "CONFIRMED"), owner, csrf=False)
    for query in ({"q": first["orderRef"].lower()}, {"q": "CAT-first", "status": "PENDING"}, {"q": "Algebra"}):
        records = test.call(f"{STAFF}?{urlencode(query)}", session=owner)[0]["data"]
        assert [row["id"] for row in records] == [first["id"]]
        assert records[0]["student"]["studentId"] == "CAT-first" and "email" not in records[0]["student"]
    assert "student" not in detail(test, student, first["id"])
    assert test.call(f"{ORDERS}?status=COMPLETED", session=student)[0]["data"] == []
    test.call(f"{ORDERS}?q=another-student", 422, session=student)
    today = day_in_manila(0).isoformat()
    assert test.call(f"{STAFF}?from={today}&to={today}", session=owner)[0]["pagination"]["total"] == 1
    assert test.call(f"{STAFF}?page=2&pageSize=1", session=owner)[0]["data"] == []
    return first["id"], accepted, (a, b, c)


def check_completion(test, owner, owner_id, student, order, payload, ids):
    a, b, c = ids
    assert transition(test, order, owner, "PENDING", "COMPLETED", 409)["code"] == "INVALID_TRANSITION"
    assert schedule(test, owner, order, pickup_at(day_in_manila(2)), status=409)["code"] == "INVALID_TRANSITION"
    test.call(f"/api/provider/books/{c}/archive", 200, "POST", {"reason": "Isolated archive"}, owner)
    archived = transition(test, order, owner, "PENDING", "CONFIRMED", 409)
    assert archived["code"] == "BOOK_ARCHIVED" and archived["bookId"] == c
    assert stock(test, *ids) == [(6, 0), (4, 0), (4, 0)] and detail(test, student, order)["status"] == "PENDING"
    test.call(f"/api/provider/books/{c}/restore", 200, "POST", session=owner)
    test.call(f"/api/provider/books/{c}/stock", 200, "POST", {"stockOnHand": 0, "reason": "Count"}, owner)
    assert transition(test, order, owner, "PENDING", "CONFIRMED", 409)["code"] == "OUT_OF_STOCK"
    assert stock(test, *ids) == [(6, 0), (4, 0), (0, 0)]
    test.call(f"/api/provider/books/{c}/stock", 200, "POST", {"stockOnHand": 4, "reason": "Count"}, owner)
    test.sql(f"CREATE TRIGGER test_reservation_failure BEFORE INSERT ON inventory_history WHEN NEW.book_id={b} "
             "AND NEW.event_type='RESERVE' BEGIN SELECT RAISE(ABORT,'isolated reservation rollback'); END")
    transition(test, order, owner, "PENDING", "CONFIRMED", 500)
    assert stock(test, *ids) == [(6, 0), (4, 0), (4, 0)]
    assert test.sql("SELECT count(*) FROM inventory_history WHERE order_id=?", (order,)) == [(0,)]
    test.sql("DROP TRIGGER test_reservation_failure")
    assert transition(test, order, owner, "PENDING", "CONFIRMED")["status"] == "CONFIRMED"
    assert stock(test, *ids) == [(6, 1), (4, 2), (4, 1)]
    test.call(f"/api/provider/books/{a}/archive", 200, "POST", {"reason": "Isolated archive"}, owner)
    test.call(f"/api/provider/books/{a}", 200, "PATCH", {"priceCentavos": 88888, "title": "Changed Algebra"}, owner)
    assert checkout(test, student, payload, 200)["items"][0]["titleSnapshot"] == "Algebra"
    assert transition(test, order, owner, "CONFIRMED", "READY_FOR_PICKUP", 409)["code"] == "PICKUP_REQUIRED"
    transition(test, order, owner, "CONFIRMED", "PREPARING")
    for time in ("2028-02-30T04:30:00Z", "2028-02-29T24:00:00Z", "2028-02-29T04:60:00Z", "2028-02-29T04:30:00",
                 "2028-02-29T04:30:00+08:00"):
        assert schedule(test, owner, order, time, status=422)["code"] == "VALIDATION_ERROR"
    assert schedule(test, owner, order, "2000-01-01T04:30:00Z", status=422)["code"] == "PICKUP_IN_PAST"
    first = pickup_at(day_in_manila(2))
    second = pickup_at(day_in_manila(3))
    schedule(test, owner, order, first, location="", status=422)
    scheduled = schedule(test, owner, order, first, instructions="Bring your order reference")
    assert scheduled["pickup"]["state"] == "UPCOMING" and scheduled["pickup"]["localTime"] == "12:30:00"
    rescheduled = schedule(test, owner, order, second, "Another counter", "Come to the left desk")
    assert rescheduled["history"][-1]["previousPickup"]["scheduledAt"] == first
    assert rescheduled["history"][-1]["pickup"]["scheduledAt"] == second
    assert len(schedule(test, owner, order, second, "Another counter", "Come to the left desk")["history"]) == len(rescheduled["history"])
    assert test.sql("SELECT count(*) FROM pickups WHERE order_id=?", (order,)) == [(1,)]
    assert test.call(f"{PICKUPS}?status=upcoming", session=owner)[0]["data"][0]["id"] == order
    transition(test, order, owner, "PREPARING", "READY_FOR_PICKUP")
    test.sql("CREATE TRIGGER test_payment_failure BEFORE INSERT ON order_payments "
             "BEGIN SELECT RAISE(ABORT,'isolated payment rollback'); END")
    transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED", 500)
    assert stock(test, *ids) == [(6, 1), (4, 2), (4, 1)]
    assert detail(test, student, order)["status"] == "READY_FOR_PICKUP"
    test.sql("DROP TRIGGER test_payment_failure")
    test.sql("UPDATE books SET reserved_stock=1 WHERE id=?", (b,))
    assert transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED", 409)["code"] == "RESERVATION_CONFLICT"
    assert stock(test, *ids) == [(6, 1), (4, 1), (4, 1)]
    test.sql("UPDATE books SET reserved_stock=2 WHERE id=?", (b,))
    done = transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED")
    assert done["status"] == "COMPLETED" and done["paymentStatus"] == "PAID" and done["pickup"]["state"] == "INACTIVE"
    assert done["totalCentavos"] == done["amountPaidCentavos"] == 38502 and done["amountDueCentavos"] == 0
    assert done["paidAt"] == done["completedAt"] and done["history"][-1]["actorUserId"] == owner_id
    assert stock(test, *ids) == [(5, 0), (2, 0), (3, 0)]
    transition(test, order, owner, "READY_FOR_PICKUP", "COMPLETED", 409)
    transition(test, order, owner, "COMPLETED", "CANCELLED", 409, "Cannot cancel")
    assert test.sql("SELECT actor_user_id,amount_centavos FROM order_payments WHERE order_id=?", (order,)) == [(owner_id, 38502)]
    assert test.sql("SELECT event_type,count(*) FROM inventory_history WHERE order_id=? GROUP BY event_type", (order,)) == [
        ("FULFILL", 3), ("RESERVE", 3)]
    schedule(test, owner, order, second, status=409)


def check_races_and_cancellation(test, owner, provider, student, other):
    last = book(test, owner, "Final copy", stock=1)
    first = checkout(test, student, submission("last-one", item(last)))["id"]
    second = checkout(test, other, submission("last-one", item(last)))["id"]
    payload = transition_payload("PENDING", "CONFIRMED")
    results = parallel(test, (f"{STAFF}/{first}/transition", "POST", owner, payload),
                       (f"{STAFF}/{second}/transition", "POST", provider, payload))
    assert sorted(code for code, _ in results) == [200, 409]
    winner = next(result["data"]["id"] for status, result in results if status == 200)
    loser = second if winner == first else first
    assert stock(test, last) == [(1, 1)]
    assert transition(test, loser, owner, "PENDING", "REJECTED", 422)["code"] == "REASON_REQUIRED"
    rejected = transition(test, loser, owner, "PENDING", "REJECTED", reason="Unavailable")
    assert rejected["amountDueCentavos"] == 0 and rejected["paymentStatus"] == "NOT_DUE" and stock(test, last) == [(1, 1)]
    winner_session = student if winner == first else other
    cancelled = test.call(f"{ORDERS}/{winner}/cancel", 200, "POST", {}, winner_session)[0]["data"]
    assert cancelled["status"] == "CANCELLED" and cancelled["totalCentavos"] == 1000 and cancelled["amountDueCentavos"] == 0
    assert stock(test, last) == [(1, 0)]
    test.call(f"{ORDERS}/{winner}/cancel", 409, "POST", session=winner_session)
    assert test.sql("SELECT count(*) FROM inventory_history WHERE order_id=? AND event_type='RELEASE'", (winner,)) == [(1,)]

    waiting = checkout(test, student, submission("cancel-race", item(last)))["id"]
    race = parallel(test, (f"{STAFF}/{waiting}/transition", "POST", provider, payload),
                    (f"{ORDERS}/{waiting}/cancel", "POST", student, {}))
    assert race[0][0] in (200, 409) and race[1][0] == 200
    assert detail(test, student, waiting)["status"] == "CANCELLED" and stock(test, last) == [(1, 0)]
    another = checkout(test, student, submission("inventory-race", item(last)))["id"]
    race = parallel(test, (f"{STAFF}/{another}/transition", "POST", provider, payload),
                    (f"/api/provider/books/{last}/stock", "POST", owner, {"stockOnHand": 0, "reason": "Count"}))
    assert sorted(code for code, _ in race) == [200, 409]
    if race[0][0] == 200:
        transition(test, another, provider, "CONFIRMED", "CANCELLED", reason="Cannot collect")
    test.call(f"/api/provider/books/{last}/stock", 200, "POST", {"stockOnHand": 1, "reason": "New count"}, owner)

    price_race = submission("price-race", item(last))
    race = parallel(test, (ORDERS, "POST", student, price_race),
                    (f"/api/provider/books/{last}", "PATCH", owner, {"priceCentavos": 1200}))
    assert race[1][0] == 200
    if race[0][0] == 201:
        assert race[0][1]["data"]["totalCentavos"] == 1000
    else:
        assert race[0][0] == 409 and race[0][1]["error"]["quote"]["totalCentavos"] == 1200

    to_cancel = checkout(test, student, submission("operational-exception", item(last, price=1200)))["id"]
    transition(test, to_cancel, owner, "PENDING", "CONFIRMED")
    transition(test, to_cancel, owner, "CONFIRMED", "PREPARING")
    test.call(f"{ORDERS}/{to_cancel}/cancel", 409, "POST", session=student)
    transition(test, to_cancel, owner, "PREPARING", "CANCELLED", 422)
    transition(test, to_cancel, owner, "PREPARING", "CANCELLED", reason="Operational exception")
    assert stock(test, last) == [(1, 0)]
    pending_cancel = checkout(test, student, submission("pending-cancel", item(last, price=1200)))["id"]
    test.call(f"{ORDERS}/{pending_cancel}/cancel", 200, "POST", session=student)
    assert test.sql("SELECT count(*) FROM inventory_history WHERE order_id=?", (pending_cancel,)) == [(0,)]

    repeated = checkout(test, student, submission("same-order-race", item(last, price=1200)))["id"]
    path = f"{STAFF}/{repeated}/transition"
    confirms = parallel(test, (path, "POST", owner, payload), (path, "POST", provider, payload))
    assert sorted(code for code, _ in confirms) == [200, 409] and stock(test, last) == [(1, 1)]
    schedule(test, owner, repeated, pickup_at(day_in_manila(2)))
    transition(test, repeated, owner, "CONFIRMED", "READY_FOR_PICKUP")
    complete = transition_payload("READY_FOR_PICKUP", "COMPLETED")
    completions = parallel(test, (path, "POST", owner, complete), (path, "POST", provider, complete))
    assert sorted(code for code, _ in completions) == [200, 409] and stock(test, last) == [(0, 0)]
    assert test.sql("SELECT amount_centavos FROM order_payments WHERE order_id=?", (repeated,)) == [(1200,)]


def check_live_schedule(test, owner, student, other):
    planned = book(test, owner, "Scheduling Integration", stock=8, price=0)
    previous = checkout(test, student, submission("before-plan", item(planned, price=0)))["id"]
    transition(test, previous, owner, "PENDING", "CONFIRMED")
    schedule(test, owner, previous, pickup_at(day_in_manila(1)))
    transition(test, previous, owner, "CONFIRMED", "READY_FOR_PICKUP")
    earlier = transition(test, previous, owner, "READY_FOR_PICKUP", "COMPLETED")
    assert earlier["paymentStatus"] == "PAID" and earlier["amountPaidCentavos"] == 0
    test.sql("UPDATE orders SET completed_at='2000-01-01T01:00:00Z' WHERE id=?", (previous,))
    cutoff = day_in_manila(5)
    deadline = cutoff + timedelta(days=2)
    plan_id = test.call("/api/study-plans", 201, "POST", {"bookId": planned, "deadlineDate": deadline.isoformat(),
                         "studyDays": 2}, student)[0]["data"]["id"]

    def recommendation():
        data = test.call(f"/api/study-plans/{plan_id}/recommendation", session=student)[0]["data"]
        assert data["latestBuy"] == cutoff.isoformat()
        return data, data["fulfillment"]

    assert recommendation()[1]["completedSincePlanCount"] == 0
    pending = checkout(test, student, submission("scheduled-late", item(planned, price=0)))["id"]
    assert recommendation()[1]["hasPendingOrder"] and not recommendation()[1]["hasReservedOrder"]
    transition(test, pending, owner, "PENDING", "CONFIRMED")
    assert recommendation()[1]["hasUnscheduledReservation"]
    schedule(test, owner, pending, pickup_at(cutoff + timedelta(days=1)))
    assert "LATE_PICKUP" in recommendation()[0]["warnings"]
    assert recommendation()[1]["latePickup"]
    timely = checkout(test, student, submission("scheduled-timely", item(planned, price=0)))["id"]
    transition(test, timely, owner, "PENDING", "CONFIRMED")
    schedule(test, owner, timely, pickup_at(cutoff))
    fulfillment = recommendation()[1]
    assert fulfillment["earliestPickupDate"] == cutoff.isoformat() and fulfillment["hasTimelyScheduledReservation"]
    assert not fulfillment["latePickup"] and "LATE_PICKUP" not in recommendation()[0]["warnings"]
    unrelated = checkout(test, other, submission("another-student", item(planned, price=0)))["id"]
    transition(test, unrelated, owner, "PENDING", "CONFIRMED")
    schedule(test, owner, unrelated, pickup_at(day_in_manila(1)))
    assert recommendation()[1]["earliestPickupDate"] == cutoff.isoformat()
    rejected = checkout(test, student, submission("excluded-rejected", item(planned, price=0)))["id"]
    transition(test, rejected, owner, "PENDING", "REJECTED", reason="Isolated test")
    assert not recommendation()[1]["hasPendingOrder"]
    test.call(f"{ORDERS}/{timely}/cancel", 200, "POST", session=student)
    assert recommendation()[1]["latePickup"]
    past = (datetime.now(timezone.utc).replace(microsecond=0) - timedelta(hours=1)).strftime("%Y-%m-%dT%H:%M:%SZ")
    test.sql("UPDATE pickups SET scheduled_at=? WHERE order_id=?", (past, pending))
    context = recommendation()[1]
    assert context["hasOverdueReservation"] and not context["hasUnscheduledReservation"] and context["earliestPickupDate"] is None
    assert not context["latePickup"]
    assert detail(test, student, pending)["pickup"]["state"] == "OVERDUE"
    assert [order["id"] for order in test.call(f"{PICKUPS}?status=overdue", session=owner)[0]["data"]] == [pending]
    assert detail(test, student, pending)["status"] == "CONFIRMED" and stock(test, planned) == [(7, 2)]
    schedule(test, owner, pending, pickup_at(cutoff))
    assert recommendation()[1]["hasTimelyScheduledReservation"]
    test.call(f"/api/provider/books/{planned}/archive", 200, "POST", {"reason": "Isolated existing reservation"}, owner)
    data, context = recommendation()
    assert data["action"] == "USE_ALTERNATIVE" and context["hasTimelyScheduledReservation"]
    transition(test, pending, owner, "CONFIRMED", "READY_FOR_PICKUP")
    transition(test, pending, owner, "READY_FOR_PICKUP", "COMPLETED")
    context = recommendation()[1]
    assert context["completedSincePlanCount"] == 1 and context["latestCompletedAt"]
    assert not context["hasReservedOrder"] and context["earliestPickupDate"] is None
    assert stock(test, planned) == [(6, 1)]


def free_port():
    with socket.socket() as socket_guard:
        socket_guard.bind(("127.0.0.1", 0))
        return socket_guard.getsockname()[1]


def check_legacy(workdir):
    path = workdir / "schema-v2.sqlite3"
    migrations = Path(__file__).resolve().parents[1] / "database" / "migrations"
    with closing(sqlite3.connect(path)) as db, db:
        for name in ("001_initial.sql", "002_auth.sql"):
            db.executescript((migrations / name).read_text(encoding="utf-8"))
        db.execute("PRAGMA application_id=0x424B544D")
        db.execute("PRAGMA user_version=2")
        db.execute("INSERT INTO users(id,role,student_id,email,full_name,course,year_level,section,password_hash,active,created_at,updated_at) "
                   "VALUES(1,'student','LEGACY','legacy@example.test','Legacy student','Course','Year','A','fixture',1,'test','test')")
        db.execute("INSERT INTO books(id,title,author,price_centavos,stock_on_hand,reserved_stock,created_at,updated_at) "
                   "VALUES(1,'Legacy book','Legacy author',909,5,1,'test','test')")
        db.execute("INSERT INTO orders(id,order_ref,student_id,status,total_centavos,payment_method,payment_status,"
                   "created_at,updated_at,completed_at,paid_at) VALUES "
                   "(1,'LEGACY-PAID',1,'COMPLETED',909,'PAY_ON_PICKUP','PAID','test','test','2001-01-01T01:00:00Z','2001-01-01T01:00:00Z'),"
                   "(2,'LEGACY-HELD',1,'CONFIRMED',909,'PAY_ON_PICKUP','UNPAID','test','test',NULL,NULL)")
        db.execute("INSERT INTO order_items(order_id,book_id,title_snapshot,author_snapshot,unit_price_centavos,quantity) "
                   "VALUES(1,1,'Legacy book','Legacy author',909,1),(2,1,'Legacy book','Legacy author',909,1)")
        db.execute("INSERT INTO pickups(order_id,scheduled_at,location,created_by,updated_by,created_at,updated_at) "
                   "VALUES(2,'2001-01-02T01:00:00Z','Legacy counter',1,1,'test','test')")
    port = free_port()
    test = CatalogTest(port, path)
    with server(path, port, workdir):
        assert test.sql("PRAGMA user_version") == [(3,)]
        owner, _ = test.account("migration-owner", "owner")
        assert detail(test, owner, 1)["amountPaidCentavos"] == 909
        assert stock(test, 1) == [(5, 1)] and detail(test, owner, 2)["pickup"]["state"] == "OVERDUE"
        refreshed = schedule(test, owner, 2, pickup_at(day_in_manila(1)))
        assert refreshed["history"][-1]["previousPickup"]["location"] == "Legacy counter"
        transition(test, 2, owner, "CONFIRMED", "CANCELLED", reason="Legacy fixture release")
        assert stock(test, 1) == [(5, 0)] and test.sql("SELECT count(*) FROM order_payments") == [(0,)]
        assert test.sql("PRAGMA foreign_key_check") == []


def main():
    with TemporaryDirectory(prefix="orders-api-", dir=Path.cwd()) as temporary:
        workdir = Path(temporary)
        database = workdir / "isolated.sqlite3"
        port = free_port()
        test = CatalogTest(port, database)
        with server(database, port, workdir):
            owner, owner_id = test.account("owner", "owner")
            provider, provider_id = test.account("provider", "provider")
            student, _ = test.account("first")
            other, _ = test.account("second")
            first, accepted, ids = check_checkout(test, owner, student, other)
            check_completion(test, owner, owner_id, student, first, accepted, ids)
            check_races_and_cancellation(test, owner, provider, student, other)
            print("Checkout, concurrent reservation and stock integrity, cancellation, pickup and payment checks passed")
            check_live_schedule(test, owner, student, other)
            print("Live study-plan integration passed")
            test.sql("UPDATE users SET active=0 WHERE id=?", (provider_id,))
            test.call(STAFF, 401, session=provider)
            test.call(f"{STAFF}/{first}/transition", 401, "POST", transition_payload("READY_FOR_PICKUP", "COMPLETED"), provider)
            total_orders = test.sql("SELECT count(*) FROM orders")
            finished = detail(test, student, first)
        with server(database, port, workdir):
            assert checkout(test, student, accepted, 200) == finished
            assert test.sql("SELECT count(*) FROM orders") == total_orders
            assert test.sql("PRAGMA foreign_key_check") == []
        check_legacy(workdir)
        print("Restart idempotency, previous schema records and legacy reservations passed")


if __name__ == "__main__":
    main()
