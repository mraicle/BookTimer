#pragma once

#include "database/database.hpp"

#include <vector>

namespace booktimer::notifications {

enum class Event {
    new_order, confirmed, rejected, preparing, ready, student_cancelled, management_cancelled,
    pickup_assigned, pickup_updated, completed, missed_pickup, restocked, low_stock, out_of_stock,
    provider_activated, staff_disabled, staff_restored, staff_revoked, password_changed
};

struct Preferences {
    bool restock_alerts = false;
    bool inventory_alerts = true;
};

struct Notification {
    std::int64_t id;
    std::int64_t order_id;
    std::int64_t book_id;
    std::string type;
    std::string title;
    std::string message;
    std::string created_at;
    std::string read_at;
};

struct Feed {
    std::vector<Notification> entries;
    std::int64_t total;
    std::int64_t unread;
};

Preferences preferences(const Database& db, std::int64_t user);
void set_preferences(const Database& db, std::int64_t user, Preferences preferences);
Feed list(const Database& db, std::int64_t user, bool unread_only, std::int64_t size, std::int64_t offset);
std::int64_t unread_count(const Database& db, std::int64_t user);
bool mark_read(const Database& db, std::int64_t user, std::int64_t id);
void mark_all_read(const Database& db, std::int64_t user);

// Call event producers within the same immediate transaction as their source writes.
void account_event(const Database& db, std::int64_t user, Event event, std::string_view key);
void order_event(const Database& db, std::int64_t history, std::int64_t order, std::int64_t actor,
                 std::string_view event, std::string_view status);
void inventory_event(const Database& db, std::int64_t history, std::int64_t book,
                     std::int64_t before, std::int64_t after, bool archived);
void evaluate_overdue(const Database& db, std::string_view now);

}
