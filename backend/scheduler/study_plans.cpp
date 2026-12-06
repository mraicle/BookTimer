#include "scheduler/study_plans.hpp"

namespace booktimer::plans {
namespace {

constexpr char columns[] = "id, book_id, deadline_date, study_days, confirmed_extension_days, extension_note, created_at, updated_at";

Plan read_plan(const Statement& row) {
    return {row.integer(0), row.integer(1),
            {row.text(2), row.integer(3), row.integer(4), row.text(5)},
            row.text(6), row.text(7)};
}

void bind_fields(Statement& sql, const Fields& fields) {
    sql.bind(3, fields.deadline_date);
    sql.bind(4, fields.study_days);
    sql.bind(5, fields.confirmed_extension_days);
    sql.bind(6, fields.extension_note);
}

std::optional<Plan> changed_plan(Statement& sql) {
    if (!sql.step()) return std::nullopt;
    auto plan = read_plan(sql);
    sql.step();
    return plan;
}

}

Page list(const Database& db, std::int64_t student_id, std::int64_t limit, std::int64_t offset) {
    auto count = db.prepare("SELECT count(*) FROM study_plans WHERE student_id = ?1;");
    count.bind(1, student_id);
    if (!count.step()) throw std::runtime_error("Could not count study plans");
    Page page{{}, count.integer(0)};

    const auto query = std::string("SELECT ") + columns +
        " FROM study_plans WHERE student_id = ?1 ORDER BY deadline_date, id LIMIT ?2 OFFSET ?3;";
    auto rows = db.prepare(query.c_str());
    rows.bind(1, student_id);
    rows.bind(2, limit);
    rows.bind(3, offset);
    while (rows.step()) page.entries.push_back(read_plan(rows));
    return page;
}

std::optional<Plan> find(const Database& db, std::int64_t student_id, std::int64_t plan_id) {
    const auto query = std::string("SELECT ") + columns + " FROM study_plans WHERE student_id = ?1 AND id = ?2;";
    auto row = db.prepare(query.c_str());
    row.bind(1, student_id);
    row.bind(2, plan_id);
    if (!row.step()) return std::nullopt;
    return read_plan(row);
}

std::optional<Plan> create(const Database& db, std::int64_t student_id, std::int64_t book_id, const Fields& fields) {
    const auto query = std::string("INSERT INTO study_plans(student_id, book_id, deadline_date, study_days, "
        "confirmed_extension_days, extension_note, created_at, updated_at) VALUES (?1, ?2, ?3, ?4, ?5, NULLIF(?6,''), "
        "strftime('%Y-%m-%dT%H:%M:%fZ','now'), strftime('%Y-%m-%dT%H:%M:%fZ','now')) "
        "ON CONFLICT(student_id, book_id) DO NOTHING RETURNING ") + columns;
    auto sql = db.prepare(query.c_str());
    sql.bind(1, student_id);
    sql.bind(2, book_id);
    bind_fields(sql, fields);
    return changed_plan(sql);
}

std::optional<Plan> update(const Database& db, std::int64_t student_id, std::int64_t plan_id, const Fields& fields) {
    const auto query = std::string("UPDATE study_plans SET deadline_date = ?3, study_days = ?4, "
        "confirmed_extension_days = ?5, extension_note = NULLIF(?6,''), updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') "
        "WHERE student_id = ?1 AND id = ?2 RETURNING ") + columns;
    auto sql = db.prepare(query.c_str());
    sql.bind(1, student_id);
    sql.bind(2, plan_id);
    bind_fields(sql, fields);
    return changed_plan(sql);
}

bool remove(const Database& db, std::int64_t student_id, std::int64_t plan_id) {
    auto sql = db.prepare("DELETE FROM study_plans WHERE student_id = ?1 AND id = ?2 RETURNING id;");
    sql.bind(1, student_id);
    sql.bind(2, plan_id);
    if (!sql.step()) return false;
    sql.step();
    return true;
}

}
