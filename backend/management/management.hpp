#pragma once

#include "database/database.hpp"

#include <optional>
#include <vector>

namespace booktimer::management {

struct Student {
    std::int64_t id;
    std::string student_id;
    std::string name;
    std::string course;
    std::string year_level;
    std::string section;
    bool active;
};

struct Students {
    std::vector<Student> entries;
    std::int64_t total;
};

std::optional<Student> find_student(const Database& db, std::int64_t id);
Students list_students(const Database& db, std::string_view query, std::string_view course, std::string_view year_level,
                       std::int64_t size, std::int64_t offset);

struct Range {
    std::string from;
    std::string until;
};

struct Period {
    std::int64_t revenue;
    std::int64_t paid_orders;
    std::int64_t legacy_paid_orders;
    std::int64_t new_orders;
    std::int64_t completed_orders;
    std::int64_t cancelled_orders;
    std::int64_t rejected_orders;
};

struct Current {
    std::int64_t pending_orders;
    std::int64_t active_orders;
    std::int64_t physical;
    std::int64_t reserved;
    std::int64_t available;
    std::int64_t low_stock_titles;
    std::int64_t out_of_stock_titles;
    std::int64_t upcoming_pickups;
    std::int64_t overdue_pickups;
};

struct InventoryAlert {
    std::int64_t id;
    std::string title;
    std::int64_t physical;
    std::int64_t reserved;
};

struct Demand {
    std::int64_t id;
    std::string title;
    std::int64_t quantity;
    bool archived;
};

struct Popular {
    std::vector<Demand> entries;
    std::int64_t total;
};

Period period_report(const Database& db, const Range& range);
Current current_report(const Database& db, std::string_view now);
std::vector<InventoryAlert> inventory_alerts(const Database& db);
Popular popular_books(const Database& db, const Range& range, std::int64_t size, std::int64_t offset);

}
