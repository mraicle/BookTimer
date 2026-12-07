#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace booktimer {

class SQLiteError : public std::runtime_error {
public:
    SQLiteError(int code, const char* operation);
    int code() const noexcept { return code_; }

private:
    int code_;
};

class Statement {
public:
    Statement(sqlite3* connection, const char* sql);
    void bind(int index, std::string_view value);
    void bind(int index, std::int64_t value);
    bool step();
    std::int64_t integer(int column) const;
    std::string text(int column) const;

private:
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement_{nullptr, sqlite3_finalize};
};

class Database {
public:
    enum class Mode { create, read_only, read_write };

    explicit Database(const std::filesystem::path& path, Mode mode = Mode::create);
    Statement prepare(const char* sql) const;
    // Only for trusted, fixed SQL such as pragmas, transactions and migrations.
    void execute(const char* sql) const;

private:
    friend class Transaction;
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> connection_{nullptr, sqlite3_close_v2};
};

class Transaction {
public:
    explicit Transaction(const Database& database);
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit();

private:
    const Database& database_;
    bool committed_ = false;
};

void initialize_database(const std::filesystem::path& path);
bool database_ready(const std::filesystem::path& path);
std::int64_t validate_database_snapshot(const std::filesystem::path& path);

}
