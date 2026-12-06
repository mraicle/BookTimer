#include "database/database.hpp"

namespace booktimer {
namespace {

void check(int code, const char* operation) {
    if (code != SQLITE_OK) {
        throw SQLiteError(code, operation);
    }
}

}

SQLiteError::SQLiteError(int code, const char* operation)
    : std::runtime_error(operation), code_(code) {}

Statement::Statement(sqlite3* connection, const char* sql) {
    sqlite3_stmt* handle = nullptr;
    const int result = sqlite3_prepare_v2(connection, sql, -1, &handle, nullptr);
    statement_.reset(handle);
    check(result, "Could not prepare SQLite statement");
}

void Statement::bind(int index, std::string_view value) {
    check(sqlite3_bind_text64(statement_.get(), index, value.empty() ? "" : value.data(),
                              value.size(), SQLITE_TRANSIENT, SQLITE_UTF8), "Could not bind text");
}

void Statement::bind(int index, std::int64_t value) {
    check(sqlite3_bind_int64(statement_.get(), index, value), "Could not bind integer");
}

bool Statement::step() {
    const int result = sqlite3_step(statement_.get());
    if (result == SQLITE_ROW) return true;
    if (result == SQLITE_DONE) return false;
    throw SQLiteError(result, "Could not run SQLite statement");
}

std::int64_t Statement::integer(int column) const {
    return sqlite3_column_int64(statement_.get(), column);
}

std::string Statement::text(int column) const {
    const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(statement_.get(), column));
    return value ? std::string(value, sqlite3_column_bytes(statement_.get(), column)) : std::string{};
}

Database::Database(const std::filesystem::path& path, Mode mode) {
    int flags = mode == Mode::read_only ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE;
    if (mode == Mode::create) flags |= SQLITE_OPEN_CREATE;
    sqlite3* handle = nullptr;
    const int result = sqlite3_open_v2(path.u8string().c_str(), &handle, flags | SQLITE_OPEN_EXRESCODE, nullptr);
    connection_.reset(handle);
    check(result, "Could not open SQLite database");
    check(sqlite3_busy_timeout(connection_.get(), 3000), "Could not set SQLite busy timeout");
    execute("PRAGMA foreign_keys = ON;");
    auto setting = prepare("PRAGMA foreign_keys;");
    if (!setting.step() || setting.integer(0) != 1) {
        throw std::runtime_error("SQLite foreign keys are unavailable");
    }
}

Statement Database::prepare(const char* sql) const {
    return Statement(connection_.get(), sql);
}

void Database::execute(const char* sql) const {
    check(sqlite3_exec(connection_.get(), sql, nullptr, nullptr, nullptr), "Could not run SQLite SQL");
}

Transaction::Transaction(const Database& database) : database_(database) {
    database_.execute("BEGIN IMMEDIATE;");
}

Transaction::~Transaction() {
    if (!committed_) {
        sqlite3_exec(database_.connection_.get(), "ROLLBACK;", nullptr, nullptr, nullptr);
    }
}

void Transaction::commit() {
    database_.execute("COMMIT;");
    committed_ = true;
}

}
