#include "management/management.hpp"
#include "catalog/books.hpp"

namespace booktimer::management {
namespace {

constexpr char student_columns[] = "id,student_id,full_name,course,year_level,section,active";
constexpr char eligible_sales[] = "WITH sold AS (SELECT o.id,coalesce(p.amount_centavos,o.total_centavos) AS paid,"
    "p.order_id IS NULL AS legacy FROM orders o LEFT JOIN order_payments p ON p.order_id=o.id "
    "WHERE o.status='COMPLETED' AND o.payment_status='PAID' "
    "AND coalesce(p.paid_at,o.paid_at)>=?1 AND coalesce(p.paid_at,o.paid_at)<?2 "
    "AND julianday(coalesce(p.paid_at,o.paid_at)) IS NOT NULL) ";

Student read_student(const Statement& row) {
    return {row.integer(0), row.text(1), row.text(2), row.text(3), row.text(4), row.text(5), row.integer(6) != 0};
}

void bind_range(Statement& query, const Range& range) {
    query.bind(1, range.from);
    query.bind(2, range.until);
}

}

std::optional<Student> find_student(const Database& db, std::int64_t id) {
    auto row = db.prepare((std::string("SELECT ") + student_columns + " FROM users WHERE id=?1 AND role='student';").c_str());
    row.bind(1, id);
    if (!row.step()) return std::nullopt;
    return read_student(row);
}

Students list_students(const Database& db, std::string_view query, std::string_view course, std::string_view year_level,
                       std::int64_t size, std::int64_t offset) {
    constexpr char where[] = " FROM users WHERE role='student' AND (?1='' OR instr(lower(full_name),lower(?1))>0 "
        "OR instr(lower(student_id),lower(?1))>0) AND (?2='' OR course=?2 COLLATE NOCASE) "
        "AND (?3='' OR year_level=?3 COLLATE NOCASE)";
    const auto bind_filters = [&](Statement& row) {
        row.bind(1, query);
        row.bind(2, course);
        row.bind(3, year_level);
    };
    auto count = db.prepare((std::string("SELECT count(*)") + where).c_str());
    bind_filters(count);
    if (!count.step()) throw std::runtime_error("Could not count students");
    Students result{{}, count.integer(0)};
    auto rows = db.prepare((std::string("SELECT ") + student_columns + where +
                           " ORDER BY full_name COLLATE NOCASE,student_id,id LIMIT ?4 OFFSET ?5;").c_str());
    bind_filters(rows);
    rows.bind(4, size);
    rows.bind(5, offset);
    while (rows.step()) result.entries.push_back(read_student(rows));
    return result;
}

Period period_report(const Database& db, const Range& range) {
    const auto sql = std::string(eligible_sales) + "SELECT coalesce(sum(paid),0),count(*),coalesce(sum(legacy),0),"
        "(SELECT count(*) FROM orders WHERE created_at>=?1 AND created_at<?2),"
        "(SELECT count(*) FROM orders WHERE status='COMPLETED' AND completed_at>=?1 AND completed_at<?2),"
        "(SELECT count(*) FROM order_history WHERE event_type='STATUS_CHANGED' AND to_status='CANCELLED' AND created_at>=?1 AND created_at<?2),"
        "(SELECT count(*) FROM order_history WHERE event_type='STATUS_CHANGED' AND to_status='REJECTED' AND created_at>=?1 AND created_at<?2) "
        "FROM sold;";
    auto row = db.prepare(sql.c_str());
    bind_range(row, range);
    if (!row.step()) throw std::runtime_error("Could not read period metrics");
    return {row.integer(0), row.integer(1), row.integer(2), row.integer(3), row.integer(4), row.integer(5), row.integer(6)};
}

Current current_report(const Database& db, std::string_view now) {
    auto row = db.prepare(
        "WITH scheduled AS (SELECT p.scheduled_at FROM pickups p JOIN orders o ON o.id=p.order_id "
        "WHERE o.status IN ('CONFIRMED','PREPARING','READY_FOR_PICKUP') AND julianday(p.scheduled_at) IS NOT NULL) "
        "SELECT (SELECT count(*) FROM orders WHERE status='PENDING'),"
        "(SELECT count(*) FROM orders WHERE status IN ('PENDING','CONFIRMED','PREPARING','READY_FOR_PICKUP')),"
        "coalesce(sum(stock_on_hand),0),coalesce(sum(reserved_stock),0),coalesce(sum(stock_on_hand-reserved_stock),0),"
        "count(CASE WHEN archived_at IS NULL AND stock_on_hand-reserved_stock BETWEEN 1 AND ?1 THEN 1 END),"
        "count(CASE WHEN archived_at IS NULL AND stock_on_hand=reserved_stock THEN 1 END),"
        "(SELECT count(*) FROM scheduled WHERE julianday(scheduled_at)>=julianday(?2)),"
        "(SELECT count(*) FROM scheduled WHERE julianday(scheduled_at)<julianday(?2)) FROM books;");
    row.bind(1, catalog::low_stock_threshold);
    row.bind(2, now);
    if (!row.step()) throw std::runtime_error("Could not read current metrics");
    return {row.integer(0), row.integer(1), row.integer(2), row.integer(3), row.integer(4), row.integer(5),
            row.integer(6), row.integer(7), row.integer(8)};
}

std::vector<InventoryAlert> inventory_alerts(const Database& db) {
    auto rows = db.prepare("SELECT id,title,stock_on_hand,reserved_stock FROM books "
        "WHERE archived_at IS NULL AND stock_on_hand-reserved_stock<=?1 "
        "ORDER BY stock_on_hand-reserved_stock,title COLLATE NOCASE,id LIMIT 20;");
    rows.bind(1, catalog::low_stock_threshold);
    std::vector<InventoryAlert> result;
    while (rows.step()) result.push_back({rows.integer(0), rows.text(1), rows.integer(2), rows.integer(3)});
    return result;
}

Popular popular_books(const Database& db, const Range& range, std::int64_t size, std::int64_t offset) {
    auto count = db.prepare((std::string(eligible_sales) +
        "SELECT count(DISTINCT i.book_id) FROM sold JOIN order_items i ON i.order_id=sold.id;").c_str());
    bind_range(count, range);
    if (!count.step()) throw std::runtime_error("Could not count sold books");
    Popular result{{}, count.integer(0)};
    auto rows = db.prepare((std::string(eligible_sales) +
        "SELECT b.id,b.title,sum(i.quantity),b.archived_at IS NOT NULL "
        "FROM sold JOIN order_items i ON i.order_id=sold.id JOIN books b ON b.id=i.book_id "
        "GROUP BY b.id ORDER BY sum(i.quantity) DESC,b.id LIMIT ?3 OFFSET ?4;").c_str());
    bind_range(rows, range);
    rows.bind(3, size);
    rows.bind(4, offset);
    while (rows.step()) result.entries.push_back({rows.integer(0), rows.text(1), rows.integer(2), rows.integer(3) != 0});
    return result;
}

}
