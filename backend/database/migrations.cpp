#include "database/database.hpp"
#include "migrations.hpp"

#include <array>

namespace booktimer {
namespace {

constexpr int application_id = 0x424B544D; // BKTM
// Append migrations in version order. The first entry is version 1.
constexpr std::array migrations_in_order{migrations::initial_schema, migrations::auth_schema, migrations::orders_schema,
                                         migrations::management_schema};
constexpr auto schema_version = static_cast<std::int64_t>(migrations_in_order.size());

std::int64_t scalar(const Database& database, const char* sql) {
    auto statement = database.prepare(sql);
    if (!statement.step()) throw std::runtime_error("Could not read SQLite metadata");
    return statement.integer(0);
}

}

void initialize_database(const std::filesystem::path& path) {
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    Database database(path);
    {
        Transaction transaction(database);
        const auto id = scalar(database, "PRAGMA application_id;");
        auto version = scalar(database, "PRAGMA user_version;");
        if (id == 0 && version == 0 && scalar(database, "SELECT count(*) FROM sqlite_schema;") == 0) {
            const auto tag = "PRAGMA application_id = " + std::to_string(application_id);
            database.execute(tag.c_str());
        } else if (id != application_id || version < 1 || version > schema_version) {
            throw std::runtime_error("Unrecognized or unsupported BookTimer schema");
        }

        while (version < schema_version) {
            database.execute(migrations_in_order[version]);
            const auto bump = "PRAGMA user_version = " + std::to_string(++version);
            database.execute(bump.c_str());
        }
        transaction.commit();
    }

    // WAL allows a readiness reader to run while another connection holds a write transaction.
    auto journal = database.prepare("PRAGMA journal_mode = WAL;");
    if (!journal.step() || journal.text(0) != "wal") {
        throw std::runtime_error("Could not enable SQLite WAL mode");
    }
}

bool database_ready(const std::filesystem::path& path) {
    Database database(path, Database::Mode::read_only);
    return scalar(database, "PRAGMA application_id;") == application_id &&
           scalar(database, "PRAGMA user_version;") == schema_version &&
           scalar(database, "SELECT count(*) FROM sqlite_schema WHERE type = 'table' AND name IN "
                            "('users', 'books', 'study_plans', 'orders', 'order_items', 'order_history', "
                            "'pickups', 'inventory_history', 'notifications', 'sessions', 'security_audit', "
                            "'order_submissions', 'order_payments', 'pickup_revisions', 'staff_invitations', "
                            "'staff_access_history', 'notification_preferences', 'missed_pickup_events');") == 18;
}

}
