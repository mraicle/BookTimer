#include "orders/orders.hpp"
#include "catalog/books.hpp"
#include "notifications/notifications.hpp"

#include <algorithm>
#include <limits>
#include <set>

namespace booktimer::orders {
namespace {

constexpr const char* status_names[] = {"PENDING", "CONFIRMED", "PREPARING", "READY_FOR_PICKUP",
                                        "COMPLETED", "CANCELLED", "REJECTED"};
constexpr char order_columns[] = "o.id,o.order_ref,o.student_id,u.full_name,u.student_id,o.status,o.total_centavos,"
    "o.payment_status,coalesce(pay.amount_centavos,CASE WHEN o.payment_status='PAID' THEN o.total_centavos ELSE 0 END),"
    "o.created_at,o.updated_at,o.completed_at,o.paid_at,o.cancellation_or_rejection_reason";
constexpr char order_tables[] = " FROM orders o JOIN users u ON u.id=o.student_id "
    "LEFT JOIN order_payments pay ON pay.order_id=o.id";

Order read_order(const Statement& row) {
    return {row.integer(0), row.text(1), row.integer(2), row.text(3), row.text(4), parse_status(row.text(5)).value(),
            row.integer(6), row.text(7), row.integer(8), row.text(9), row.text(10), row.text(11), row.text(12), row.text(13)};
}

Order saved_order(const Database& db, std::int64_t id) {
    return find_order(db, id).value();
}

std::int64_t line_total(std::int64_t price, std::int64_t quantity) {
    if (price < 0 || quantity <= 0 || price > std::numeric_limits<std::int64_t>::max() / quantity) {
        throw std::runtime_error("Order line is outside the supported monetary range");
    }
    return price * quantity;
}

void validate_selections(const std::vector<Selection>& selections) {
    if (selections.empty() || selections.size() > max_lines) {
        throw OrderError{422, "VALIDATION_ERROR", "Include between 1 and 50 different books."};
    }
    std::set<std::int64_t> seen;
    for (const auto& selection : selections) {
        if (selection.book_id < 1 || selection.quantity < 1 || selection.quantity > max_quantity) {
            throw OrderError{422, "VALIDATION_ERROR", "Enter a valid book and a quantity between 1 and 100."};
        }
        if (!seen.insert(selection.book_id).second) {
            throw OrderError{422, "DUPLICATE_BOOK", "Include each book at most once.", selection.book_id};
        }
    }
}

std::string accepted_items(std::vector<Selection>& selections) {
    std::sort(selections.begin(), selections.end(), [](const auto& left, const auto& right) {
        return left.book_id < right.book_id;
    });
    std::string result;
    for (const auto& selection : selections) {
        result += std::to_string(selection.book_id) + ":" + std::to_string(selection.quantity) +
                  ":" + std::to_string(selection.expected_price) + ";";
    }
    return result;
}

std::int64_t insert_order(const Database& db, std::int64_t student, std::int64_t total) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto insert = db.prepare("INSERT INTO orders(order_ref,student_id,status,total_centavos,payment_method,payment_status,"
            "created_at,updated_at) VALUES ('BT-'||hex(randomblob(8)),?1,'PENDING',?2,'PAY_ON_PICKUP','UNPAID',"
            "strftime('%Y-%m-%dT%H:%M:%fZ','now'),strftime('%Y-%m-%dT%H:%M:%fZ','now')) "
            "ON CONFLICT(order_ref) DO NOTHING RETURNING id;");
        insert.bind(1, student);
        insert.bind(2, total);
        if (insert.step()) {
            const auto id = insert.integer(0);
            insert.step();
            return id;
        }
    }
    throw std::runtime_error("Could not allocate a unique order reference");
}

bool can_transition(Status current, Status target, bool management) {
    if (!management) return target == Status::cancelled && (current == Status::pending || current == Status::confirmed);
    if (target == Status::cancelled) return active(current);
    switch (current) {
        case Status::pending: return target == Status::confirmed || target == Status::rejected;
        case Status::confirmed: return target == Status::preparing || target == Status::ready_for_pickup;
        case Status::preparing: return target == Status::ready_for_pickup;
        case Status::ready_for_pickup: return target == Status::completed;
        default: return false;
    }
}

void apply_inventory(const Database& db, const Order& order, std::int64_t actor, Status target) {
    const bool reserve = target == Status::confirmed;
    const bool fulfill = target == Status::completed;
    const bool release = target == Status::cancelled && reserved(order.status);
    if (!reserve && !fulfill && !release) return;
    const auto lines = order_lines(db, order.id);
    if (lines.empty()) throw OrderError{409, "ORDER_EMPTY", "The order has no items."};

    // Active order lines identify reservation claims. Verify the aggregate before using any claim.
    constexpr char sufficient_claims[] = " AND reserved_stock >= (SELECT coalesce(sum(i.quantity),0) "
        "FROM order_items i JOIN orders o ON o.id=i.order_id WHERE i.book_id=books.id "
        "AND o.status IN ('CONFIRMED','PREPARING','READY_FOR_PICKUP')) RETURNING id;";
    const auto reserve_sql = std::string("UPDATE books SET reserved_stock=reserved_stock+?1, "
        "updated_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id=?2 AND archived_at IS NULL "
        "AND stock_on_hand-reserved_stock>=?1") + sufficient_claims;
    const auto release_sql = std::string("UPDATE books SET reserved_stock=reserved_stock-?1, "
        "stock_on_hand=stock_on_hand-?3, updated_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') "
        "WHERE id=?2 AND reserved_stock>=?1") + sufficient_claims;
    for (const auto& line : lines) {
        const auto physical_delta = fulfill ? -line.quantity : 0;
        const auto reserved_delta = reserve ? line.quantity : -line.quantity;
        const auto book = catalog::find_book(db, line.book_id);
        if (!book) throw OrderError{409, "RESERVATION_CONFLICT", "An order book is missing.", line.book_id};
        if (reserve) {
            if (book->archived()) {
                throw OrderError{409, "BOOK_ARCHIVED", "An order book is archived.", line.book_id};
            }
            if (book->available() < line.quantity) {
                throw OrderError{409, "OUT_OF_STOCK", "An order book has insufficient available stock.", line.book_id};
            }
        }
        auto update = db.prepare(reserve ? reserve_sql.c_str() : release_sql.c_str());
        update.bind(1, line.quantity);
        update.bind(2, line.book_id);
        if (!reserve) update.bind(3, -physical_delta);
        if (!update.step()) {
            throw OrderError{409, "RESERVATION_CONFLICT", "Inventory and order reservations do not agree.", line.book_id};
        }
        update.step();
        auto audit = db.prepare("INSERT INTO inventory_history(book_id,actor_user_id,order_id,event_type,stock_delta,"
            "reserved_delta,created_at) VALUES (?1,?2,?3,?4,?5,?6,strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
        audit.bind(1, line.book_id);
        audit.bind(2, actor);
        audit.bind(3, order.id);
        audit.bind(4, reserve ? "RESERVE" : fulfill ? "FULFILL" : "RELEASE");
        audit.bind(5, physical_delta);
        audit.bind(6, reserved_delta);
        if (!audit.step()) throw std::runtime_error("Could not record inventory audit");
        const auto history_id = audit.integer(0);
        audit.step();
        notifications::inventory_event(db, history_id, line.book_id, book->available(),
                                       book->available() + physical_delta - reserved_delta, book->archived());
    }
}

}

const char* status_name(Status status) {
    return status_names[static_cast<std::size_t>(status)];
}

std::optional<Status> parse_status(std::string_view status) {
    for (std::size_t index = 0; index < std::size(status_names); ++index) {
        if (status == status_names[index]) return static_cast<Status>(index);
    }
    return std::nullopt;
}

bool reserved(Status status) {
    return status == Status::confirmed || status == Status::preparing || status == Status::ready_for_pickup;
}

bool active(Status status) {
    return status == Status::pending || reserved(status);
}

std::optional<Order> find_order(const Database& db, std::int64_t id, std::int64_t student_id) {
    const auto sql = std::string("SELECT ") + order_columns + order_tables +
        " WHERE o.id=?1 AND (?2=0 OR o.student_id=?2);";
    auto row = db.prepare(sql.c_str());
    row.bind(1, id);
    row.bind(2, student_id);
    if (!row.step()) return std::nullopt;
    return read_order(row);
}

Page list_orders(const Database& db, const Filter& filter) {
    std::string conditions = " WHERE (?1=0 OR o.student_id=?1) AND (?2='' OR o.status=?2) "
        "AND (?3=0 OR o.status IN ('PENDING','CONFIRMED','PREPARING','READY_FOR_PICKUP')) "
        "AND (?4='' OR instr(lower(o.order_ref),lower(?4))>0 OR instr(lower(u.full_name),lower(?4))>0 "
        "OR instr(lower(u.student_id),lower(?4))>0 OR EXISTS(SELECT 1 FROM order_items i "
        "WHERE i.order_id=o.id AND instr(lower(i.title_snapshot),lower(?4))>0))";
    const bool pickups = !filter.pickup_state.empty();
    const auto tables = std::string(order_tables) +
        (pickups ? " JOIN pickups p ON p.order_id=o.id" : "");
    const auto date_column = pickups ? "p.scheduled_at" : "o.created_at";
    conditions += std::string(" AND (?5='' OR ") + date_column + ">=?5) AND (?6='' OR " + date_column + "<?6)";
    if (pickups) {
        conditions += " AND o.status IN ('CONFIRMED','PREPARING','READY_FOR_PICKUP') "
            "AND (?7='all' OR (?7='upcoming' AND p.scheduled_at>=?8) OR (?7='overdue' AND p.scheduled_at<?8))";
    }
    const auto bind_filters = [&](Statement& statement) {
        statement.bind(1, filter.student_id);
        statement.bind(2, filter.status ? status_name(*filter.status) : "");
        statement.bind(3, static_cast<std::int64_t>(filter.active_only));
        statement.bind(4, filter.query);
        statement.bind(5, filter.from);
        statement.bind(6, filter.until);
        if (pickups) {
            statement.bind(7, filter.pickup_state);
            statement.bind(8, filter.now);
        }
    };
    auto count = db.prepare(("SELECT count(*)" + tables + conditions).c_str());
    bind_filters(count);
    if (!count.step()) throw std::runtime_error("Could not count orders");
    Page page{{}, count.integer(0)};
    const auto sorting = pickups ? " ORDER BY p.scheduled_at,o.id" : " ORDER BY julianday(o.created_at) DESC,o.id DESC";
    auto rows = db.prepare((std::string("SELECT ") + order_columns + tables + conditions +
                           sorting + " LIMIT ?9 OFFSET ?10;").c_str());
    bind_filters(rows);
    rows.bind(9, filter.limit);
    rows.bind(10, filter.offset);
    while (rows.step()) page.orders.push_back(read_order(rows));
    return page;
}

std::vector<Line> order_lines(const Database& db, std::int64_t id) {
    auto rows = db.prepare("SELECT book_id,quantity,unit_price_centavos,title_snapshot,author_snapshot "
                           "FROM order_items WHERE order_id=?1 ORDER BY id;");
    rows.bind(1, id);
    std::vector<Line> lines;
    while (rows.step()) {
        lines.push_back({rows.integer(0), rows.integer(1), rows.integer(2), line_total(rows.integer(2), rows.integer(1)),
                         rows.text(3), rows.text(4), std::nullopt});
    }
    return lines;
}

std::int64_t record_history(const Database& db, std::int64_t order, std::int64_t actor, std::string_view event,
                            std::string_view from, std::string_view to, std::string_view reason) {
    auto insert = db.prepare("INSERT INTO order_history(order_id,actor_user_id,event_type,from_status,to_status,reason,created_at) "
                             "VALUES(?1,?2,?3,NULLIF(?4,''),NULLIF(?5,''),NULLIF(?6,''),strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
    insert.bind(1, order);
    insert.bind(2, actor);
    insert.bind(3, event);
    insert.bind(4, from);
    insert.bind(5, to);
    insert.bind(6, reason);
    if (!insert.step()) throw std::runtime_error("Could not record order history");
    const auto id = insert.integer(0);
    insert.step();
    notifications::order_event(db, id, order, actor, event, to);
    return id;
}

std::vector<History> order_history(const Database& db, std::int64_t id) {
    auto rows = db.prepare("SELECT h.event_type,h.actor_user_id,h.from_status,h.to_status,h.reason,h.created_at,"
        "r.scheduled_at,r.location,r.instructions,r.previous_scheduled_at,r.previous_location,r.previous_instructions "
        "FROM order_history h LEFT JOIN pickup_revisions r ON r.history_id=h.id WHERE h.order_id=?1 ORDER BY h.id;");
    rows.bind(1, id);
    std::vector<History> results;
    while (rows.step()) {
        History history{rows.text(0), rows.integer(1), rows.text(2), rows.text(3), rows.text(4), rows.text(5), {}, {}};
        if (!rows.text(6).empty()) history.pickup = Pickup{rows.text(6), rows.text(7), rows.text(8)};
        if (!rows.text(9).empty()) history.previous_pickup = Pickup{rows.text(9), rows.text(10), rows.text(11)};
        results.push_back(std::move(history));
    }
    return results;
}

Quote quote_order(const Database& db, const std::vector<Selection>& selections) {
    validate_selections(selections);
    Quote quote;
    for (const auto& selection : selections) {
        const auto book = catalog::find_book(db, selection.book_id);
        if (!book) throw OrderError{404, "BOOK_NOT_FOUND", "A selected book does not exist.", selection.book_id};
        if (book->archived()) throw OrderError{409, "BOOK_ARCHIVED", "A selected book is archived.", selection.book_id};
        if (book->available() < selection.quantity) {
            throw OrderError{409, "OUT_OF_STOCK", "A selected book has insufficient available stock.", selection.book_id};
        }
        const auto price = book->details.price_centavos;
        if (price > catalog::max_price_centavos) {
            throw OrderError{409, "PRICE_OUT_OF_RANGE", "A catalog price needs staff review.", selection.book_id};
        }
        const auto subtotal = line_total(price, selection.quantity);
        if (subtotal > std::numeric_limits<std::int64_t>::max() - quote.total) {
            throw std::runtime_error("Order total exceeds the supported monetary range");
        }
        quote.total += subtotal;
        quote.lines.push_back({book->id, selection.quantity, price, subtotal, book->details.title, book->details.author,
                               book->available()});
    }
    return quote;
}

Submission submit_order(const Database& db, std::int64_t student, std::string_view key, std::vector<Selection> selections) {
    validate_selections(selections);
    const auto accepted = accepted_items(selections);
    {
        auto existing = db.prepare("SELECT accepted_items,order_id FROM order_submissions WHERE student_id=?1 AND idempotency_key=?2;");
        existing.bind(1, student);
        existing.bind(2, key);
        if (existing.step()) {
            if (existing.text(0) != accepted) {
                throw OrderError{409, "IDEMPOTENCY_CONFLICT", "This submission key already belongs to a different request."};
            }
            return {saved_order(db, existing.integer(1)), true};
        }
    }
    auto quote = quote_order(db, selections);
    for (std::size_t index = 0; index < selections.size(); ++index) {
        if (selections[index].expected_price != quote.lines[index].unit_price) {
            throw OrderError{409, "PRICE_CHANGED", "Review and accept the updated quote before submitting.", 0, std::move(quote)};
        }
    }
    const auto id = insert_order(db, student, quote.total);
    for (const auto& line : quote.lines) {
        auto insert = db.prepare("INSERT INTO order_items(order_id,book_id,title_snapshot,author_snapshot,unit_price_centavos,quantity) "
                                 "VALUES(?1,?2,?3,?4,?5,?6);");
        insert.bind(1, id);
        insert.bind(2, line.book_id);
        insert.bind(3, line.title);
        insert.bind(4, line.author);
        insert.bind(5, line.unit_price);
        insert.bind(6, line.quantity);
        insert.step();
    }
    auto submission = db.prepare("INSERT INTO order_submissions(student_id,idempotency_key,accepted_items,order_id) VALUES(?1,?2,?3,?4);");
    submission.bind(1, student);
    submission.bind(2, key);
    submission.bind(3, accepted);
    submission.bind(4, id);
    submission.step();
    record_history(db, id, student, "CREATED", {}, "PENDING");
    return {saved_order(db, id), false};
}

Order transition_order(const Database& db, const Order& order, std::int64_t actor, bool management,
                       Status expected, Status target, std::string_view reason) {
    if (order.status != expected || !can_transition(order.status, target, management)) {
        throw OrderError{409, "INVALID_TRANSITION", "The order cannot move to that status from its current status."};
    }
    if (management && (target == Status::cancelled || target == Status::rejected) && reason.empty()) {
        throw OrderError{422, "REASON_REQUIRED", "Enter a reason for this change."};
    }
    if (target == Status::ready_for_pickup || target == Status::completed) {
        const auto pickup = current_pickup(db, order.id);
        if (!pickup || pickup->location.empty() || !parse_timestamp(pickup->scheduled_at)) {
            throw OrderError{409, "PICKUP_REQUIRED", "A complete pickup schedule is required."};
        }
    }
    apply_inventory(db, order, actor, target);
    auto update = db.prepare("UPDATE orders SET status=?1,updated_at=strftime('%Y-%m-%dT%H:%M:%fZ','now'),"
        "payment_status=CASE WHEN ?1='COMPLETED' THEN 'PAID' WHEN ?1 IN ('CANCELLED','REJECTED') THEN 'NOT_DUE' ELSE 'UNPAID' END,"
        "completed_at=CASE WHEN ?1='COMPLETED' THEN strftime('%Y-%m-%dT%H:%M:%fZ','now') END,"
        "paid_at=CASE WHEN ?1='COMPLETED' THEN strftime('%Y-%m-%dT%H:%M:%fZ','now') END,"
        "cancellation_or_rejection_reason=CASE WHEN ?1 IN ('CANCELLED','REJECTED') THEN NULLIF(?4,'') END "
        "WHERE id=?2 AND status=?3 RETURNING id;");
    update.bind(1, status_name(target));
    update.bind(2, order.id);
    update.bind(3, status_name(expected));
    update.bind(4, reason);
    if (!update.step()) throw OrderError{409, "INVALID_TRANSITION", "The order status has changed."};
    update.step();
    if (target == Status::completed) {
        auto payment = db.prepare("INSERT INTO order_payments(order_id,actor_user_id,amount_centavos,paid_at) "
                                  "SELECT id,?1,total_centavos,paid_at FROM orders WHERE id=?2;");
        payment.bind(1, actor);
        payment.bind(2, order.id);
        payment.step();
    }
    record_history(db, order.id, actor, "STATUS_CHANGED", status_name(expected), status_name(target), reason);
    return saved_order(db, order.id);
}

}
