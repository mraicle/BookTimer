#pragma once

#include "database/database.hpp"

#include <optional>
#include <vector>

namespace booktimer::plans {

struct Fields {
    std::string deadline_date;
    std::int64_t study_days = 0;
    std::int64_t confirmed_extension_days = 0;
    std::string extension_note;
};

struct Plan {
    std::int64_t id;
    std::int64_t book_id;
    Fields fields;
    std::string created_at;
    std::string updated_at;
};

struct Page {
    std::vector<Plan> entries;
    std::int64_t total;
};

Page list(const Database& db, std::int64_t student_id, std::int64_t limit, std::int64_t offset);
std::optional<Plan> find(const Database& db, std::int64_t student_id, std::int64_t plan_id);
std::optional<Plan> create(const Database& db, std::int64_t student_id, std::int64_t book_id, const Fields& fields);
std::optional<Plan> update(const Database& db, std::int64_t student_id, std::int64_t plan_id, const Fields& fields);
bool remove(const Database& db, std::int64_t student_id, std::int64_t plan_id);

}
