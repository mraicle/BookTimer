#include "notifications/notifications.hpp"
#include "catalog/books.hpp"

namespace booktimer::notifications {
namespace {

struct Message {
    const char* type;
    const char* title;
    const char* text;
};

Message message(Event event) {
    switch (event) {
        case Event::new_order: return {"ORDER_SUBMITTED", "New order", "A new order is pending confirmation."};
        case Event::confirmed: return {"ORDER_CONFIRMED", "Order confirmed", "Your books are reserved."};
        case Event::rejected: return {"ORDER_REJECTED", "Order rejected", "Open the order for details."};
        case Event::preparing: return {"ORDER_PREPARING", "Order preparation started", "Staff are preparing your books."};
        case Event::ready: return {"ORDER_READY", "Ready for pickup", "Open the order to see your pickup details."};
        case Event::student_cancelled: return {"ORDER_CANCELLED", "Student cancelled an order", "Open the order for details."};
        case Event::management_cancelled: return {"ORDER_CANCELLED", "Order cancelled", "Open your order for details."};
        case Event::pickup_assigned: return {"PICKUP_ASSIGNED", "Pickup scheduled", "Open the order to see the schedule."};
        case Event::pickup_updated: return {"PICKUP_UPDATED", "Pickup rescheduled", "Open the order to see the new schedule."};
        case Event::completed: return {"ORDER_COMPLETED", "Order completed", "The books were marked collected and payment was recorded."};
        case Event::missed_pickup: return {"PICKUP_MISSED", "Pickup time passed", "Open the order to review the schedule and next steps."};
        case Event::restocked: return {"BOOK_RESTOCKED", "Planned book available", "Check the catalog for current availability."};
        case Event::low_stock: return {"LOW_STOCK", "Low book stock", "A catalog book has reached the low stock threshold."};
        case Event::out_of_stock: return {"OUT_OF_STOCK", "Book out of stock", "A catalog book has no available copies."};
        case Event::provider_activated: return {"STAFF_ACTIVATED", "Provider account activated", "Your management access is active."};
        case Event::staff_disabled: return {"STAFF_DISABLED", "Staff access disabled", "Existing sessions were signed out."};
        case Event::staff_restored: return {"STAFF_RESTORED", "Staff access restored", "Sign in again to use management access."};
        case Event::staff_revoked: return {"STAFF_REVOKED", "Staff access revoked", "Your management access was revoked."};
        case Event::password_changed: return {"PASSWORD_CHANGED", "Password changed", "Existing sessions were signed out."};
    }
    throw std::logic_error("Unknown notification event");
}

// Every audience query selects users, so a single event can fan out in one statement.
void deliver(const Database& db, Event event, std::string_view key, const char* audience,
             std::int64_t order = 0, std::int64_t book = 0, std::int64_t user = 0) {
    const auto copy = message(event);
    const auto sql = std::string("INSERT INTO notifications(user_id,order_id,book_id,type,title,message,created_at,event_key) "
        "SELECT u.id,NULLIF(?1,0),NULLIF(?2,0),?3,?4,?5,strftime('%Y-%m-%dT%H:%M:%fZ','now'),?6 "
        "FROM users u WHERE ") + audience +
        " ON CONFLICT(user_id,event_key) WHERE event_key IS NOT NULL DO NOTHING;";
    auto insert = db.prepare(sql.c_str());
    insert.bind(1, order);
    insert.bind(2, book);
    insert.bind(3, copy.type);
    insert.bind(4, copy.title);
    insert.bind(5, copy.text);
    insert.bind(6, key);
    if (user) insert.bind(7, user);
    insert.step();
}

constexpr char management[] = "u.active=1 AND u.role IN ('provider','owner')";
constexpr char inventory_recipients[] = "u.active=1 AND u.role IN ('provider','owner') "
    "AND coalesce((SELECT inventory_alerts FROM notification_preferences WHERE user_id=u.id),1)=1";
constexpr char restock_recipients[] = "u.active=1 AND u.role='student' "
    "AND EXISTS (SELECT 1 FROM notification_preferences p WHERE p.user_id=u.id AND p.restock_alerts=1) "
    "AND EXISTS (SELECT 1 FROM study_plans s WHERE s.student_id=u.id AND s.book_id=?2 "
    "AND date(s.deadline_date, s.confirmed_extension_days || ' days')>=date('now','+8 hours'))";
constexpr char order_student[] = "u.id=(SELECT student_id FROM orders WHERE id=?1)";

}

Preferences preferences(const Database& db, std::int64_t user) {
    auto row = db.prepare("SELECT restock_alerts,inventory_alerts FROM notification_preferences WHERE user_id=?1;");
    row.bind(1, user);
    if (!row.step()) return {};
    return {row.integer(0) != 0, row.integer(1) != 0};
}

void set_preferences(const Database& db, std::int64_t user, Preferences value) {
    auto upsert = db.prepare("INSERT INTO notification_preferences(user_id,restock_alerts,inventory_alerts) VALUES(?1,?2,?3) "
        "ON CONFLICT(user_id) DO UPDATE SET restock_alerts=excluded.restock_alerts,inventory_alerts=excluded.inventory_alerts;");
    upsert.bind(1, user);
    upsert.bind(2, static_cast<std::int64_t>(value.restock_alerts));
    upsert.bind(3, static_cast<std::int64_t>(value.inventory_alerts));
    upsert.step();
}

Feed list(const Database& db, std::int64_t user, bool unread_only, std::int64_t size, std::int64_t offset) {
    auto count = db.prepare("SELECT count(*),count(*)-count(read_at) FROM notifications WHERE user_id=?1;");
    count.bind(1, user);
    if (!count.step()) throw std::runtime_error("Could not count notifications");
    const auto unread = count.integer(1);
    Feed feed{{}, unread_only ? unread : count.integer(0), unread};
    auto rows = db.prepare("SELECT id,order_id,book_id,type,title,message,created_at,read_at FROM notifications "
        "WHERE user_id=?1 AND (?2=0 OR read_at IS NULL) ORDER BY id DESC LIMIT ?3 OFFSET ?4;");
    rows.bind(1, user);
    rows.bind(2, static_cast<std::int64_t>(unread_only));
    rows.bind(3, size);
    rows.bind(4, offset);
    while (rows.step()) {
        feed.entries.push_back({rows.integer(0), rows.integer(1), rows.integer(2), rows.text(3),
                                rows.text(4), rows.text(5), rows.text(6), rows.text(7)});
    }
    return feed;
}

std::int64_t unread_count(const Database& db, std::int64_t user) {
    auto count = db.prepare("SELECT count(*) FROM notifications WHERE user_id=?1 AND read_at IS NULL;");
    count.bind(1, user);
    if (!count.step()) throw std::runtime_error("Could not count unread notifications");
    return count.integer(0);
}

bool mark_read(const Database& db, std::int64_t user, std::int64_t id) {
    auto update = db.prepare("UPDATE notifications SET read_at=coalesce(read_at,strftime('%Y-%m-%dT%H:%M:%fZ','now')) "
                             "WHERE user_id=?1 AND id=?2 RETURNING id;");
    update.bind(1, user);
    update.bind(2, id);
    if (!update.step()) return false;
    update.step();
    return true;
}

void mark_all_read(const Database& db, std::int64_t user) {
    auto update = db.prepare("UPDATE notifications SET read_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') "
                             "WHERE user_id=?1 AND read_at IS NULL;");
    update.bind(1, user);
    update.step();
}

void account_event(const Database& db, std::int64_t user, Event event, std::string_view key) {
    deliver(db, event, key, "u.id=?7", 0, 0, user);
}

void order_event(const Database& db, std::int64_t history, std::int64_t order, std::int64_t actor,
                 std::string_view event, std::string_view status) {
    const auto key = "order:" + std::to_string(history);
    if (event == "CREATED") deliver(db, Event::new_order, key, management, order);
    else if (event == "PICKUP_ASSIGNED") deliver(db, Event::pickup_assigned, key, order_student, order);
    else if (event == "PICKUP_UPDATED") deliver(db, Event::pickup_updated, key, order_student, order);
    else if (status == "CONFIRMED") deliver(db, Event::confirmed, key, order_student, order);
    else if (status == "REJECTED") deliver(db, Event::rejected, key, order_student, order);
    else if (status == "PREPARING") deliver(db, Event::preparing, key, order_student, order);
    else if (status == "READY_FOR_PICKUP") deliver(db, Event::ready, key, order_student, order);
    else if (status == "COMPLETED") deliver(db, Event::completed, key, order_student, order);
    else if (status == "CANCELLED") {
        auto row = db.prepare("SELECT student_id FROM orders WHERE id=?1;");
        row.bind(1, order);
        if (!row.step()) throw std::runtime_error("Order notification is missing an order");
        const bool student = row.integer(0) == actor;
        deliver(db, student ? Event::student_cancelled : Event::management_cancelled,
                key, student ? management : order_student, order);
    }
}

void inventory_event(const Database& db, std::int64_t history, std::int64_t book,
                     std::int64_t before, std::int64_t after, bool archived) {
    if (archived || before == after) return;
    const auto key = "inventory:" + std::to_string(history);
    if (before == 0 && after > 0) deliver(db, Event::restocked, key, restock_recipients, 0, book);
    if (after == 0) deliver(db, Event::out_of_stock, key, inventory_recipients, 0, book);
    else if (after <= catalog::low_stock_threshold && (before == 0 || before > catalog::low_stock_threshold)) {
        deliver(db, Event::low_stock, key, inventory_recipients, 0, book);
    }
}

void evaluate_overdue(const Database& db, std::string_view now) {
    // A pre-003 pickup without a revision has revision zero. Rescheduling gives it a new event ID.
    auto rows = db.prepare(
        "WITH candidates AS (SELECT p.id AS pickup_id,p.order_id,"
        "coalesce((SELECT max(h.id) FROM order_history h JOIN pickup_revisions r ON r.history_id=h.id "
        "WHERE h.order_id=p.order_id),0) AS revision_id, p.scheduled_at "
        "FROM pickups p JOIN orders o ON o.id=p.order_id "
        "WHERE o.status IN ('CONFIRMED','PREPARING','READY_FOR_PICKUP') "
        "AND p.scheduled_at<?1 AND julianday(p.scheduled_at)<julianday(?1)) "
        "SELECT pickup_id,order_id,revision_id FROM candidates c WHERE NOT EXISTS "
        "(SELECT 1 FROM missed_pickup_events m WHERE m.pickup_id=c.pickup_id AND m.revision_id=c.revision_id) "
        "ORDER BY scheduled_at,pickup_id LIMIT 32;");
    rows.bind(1, now);
    struct Missed { std::int64_t pickup; std::int64_t order; std::int64_t revision; };
    std::vector<Missed> batch;
    while (rows.step()) batch.push_back({rows.integer(0), rows.integer(1), rows.integer(2)});
    for (const auto& entry : batch) {
        auto processed = db.prepare("INSERT INTO missed_pickup_events(pickup_id,revision_id) VALUES(?1,?2);");
        processed.bind(1, entry.pickup);
        processed.bind(2, entry.revision);
        processed.step();
        const auto key = "missed:" + std::to_string(entry.pickup) + ":" + std::to_string(entry.revision);
        deliver(db, Event::missed_pickup, key,
                "u.id=(SELECT student_id FROM orders WHERE id=?1) OR (u.active=1 AND u.role IN ('provider','owner'))", entry.order);
    }
}

}
