#include "database/database.hpp"

#include <chrono>
#include <iostream>

namespace {

using booktimer::Database;
using booktimer::Transaction;
const char* insert_book = "INSERT INTO books(title, author, price_centavos, stock_on_hand, created_at, updated_at) "
                          "VALUES (?1, 'Fictional author', ?2, ?3, '2026-12-06T00:00:00Z', '2026-12-06T00:00:00Z');";

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::int64_t scalar(const Database& database, const char* sql) {
    auto statement = database.prepare(sql);
    expect(statement.step(), "Test query returned no row");
    return statement.integer(0);
}

void add_book(const Database& database, std::string_view title, std::int64_t price, std::int64_t stock) {
    auto statement = database.prepare(insert_book);
    statement.bind(1, title);
    statement.bind(2, price);
    statement.bind(3, stock);
    expect(!statement.step(), "Insert returned an unexpected row");
}

template <typename Operation>
void expect_constraint(int code, Operation operation) {
    try {
        operation();
    } catch (const booktimer::SQLiteError& error) {
        expect(error.code() == code, "Unexpected SQLite error code");
        return;
    }
    throw std::runtime_error("Expected a SQLite constraint error");
}

}

int main() {
    const auto name = "database-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto directory = std::filesystem::current_path() / name;
    const auto path = directory / "test.sqlite3";
    int result = 0;
    bool created_directory = false;
    try {
        created_directory = std::filesystem::create_directory(directory);
        if (!created_directory) throw std::runtime_error("Could not isolate test database");
        booktimer::initialize_database(path);
        expect(booktimer::database_ready(path), "Migrated database is not ready");
        {
            Database database(path);
            expect(scalar(database, "PRAGMA user_version;") == 3, "Migration version is wrong");
            expect(scalar(database, "PRAGMA foreign_keys;") == 1, "Foreign key enforcement is disabled");
            expect(scalar(database, "SELECT (SELECT count(*) FROM books) + (SELECT count(*) FROM users) + "
                                    "(SELECT count(*) FROM study_plans) + (SELECT count(*) FROM orders) + "
                                    "(SELECT count(*) FROM pickups);") == 0, "Initial database is not empty");
            expect_constraint(SQLITE_CONSTRAINT_FOREIGNKEY, [&] {
                database.execute("INSERT INTO notifications(user_id, type, title, message, created_at) "
                                 "VALUES (999, 'PREVIEW', 'Example', 'Example', '2026-12-06T00:00:00Z');");
            });
            expect_constraint(SQLITE_CONSTRAINT_CHECK, [&] { add_book(database, "Invalid price", -1, 1); });
            expect_constraint(SQLITE_CONSTRAINT_CHECK, [&] { add_book(database, "Invalid stock", 100, -1); });

            add_book(database, "A student's test book", 12500, 2);
            expect_constraint(SQLITE_CONSTRAINT_CHECK, [&] { database.execute("UPDATE books SET reserved_stock = 3;"); });
            database.execute("INSERT INTO users(role, student_id, email, full_name, course, year_level, section, "
                             "password_hash, active, created_at, updated_at) VALUES "
                             "('student', 'TEST-1', 'fixture@example.test', 'Fictional Student', 'Test', '1', 'A', "
                             "'test-fixture-only', 0, '2026-12-06T00:00:00Z', '2026-12-06T00:00:00Z');");
            expect_constraint(SQLITE_CONSTRAINT_UNIQUE, [&] {
                database.execute("INSERT INTO users(role, email, full_name, password_hash, active, created_at, updated_at) "
                                 "VALUES ('provider', 'FIXTURE@example.test', 'Duplicate', 'test-fixture-only', 0, '', '');");
            });
            expect_constraint(SQLITE_CONSTRAINT_CHECK, [&] {
                database.execute("INSERT INTO orders(order_ref, student_id, status, payment_method, payment_status, "
                                 "total_centavos, created_at, updated_at) VALUES "
                                 "('TEST-ORDER', 1, 'PENDING', 'PAY_ON_PICKUP', 'PAID', 100, '', '');");
            });
            {
                Transaction transaction(database);
                add_book(database, "Rolled back", 200, 3);
                expect_constraint(SQLITE_CONSTRAINT_CHECK, [&] { add_book(database, "Invalid row", -12, 1); });
                Database reader(path, Database::Mode::read_only);
                expect(scalar(reader, "PRAGMA foreign_keys;") == 1, "Read-only connection disabled foreign keys");
                expect(scalar(reader, "SELECT count(*) FROM books;") == 1, "Reader saw an uncommitted write");
            }
            expect(scalar(database, "SELECT count(*) FROM books;") == 1, "Uncommitted transaction was not rolled back");
            {
                Transaction transaction(database);
                add_book(database, "Committed", 345, 1);
                transaction.commit();
            }
        }
        booktimer::initialize_database(path);
        {
            Database reopened(path, Database::Mode::read_only);
            auto query = reopened.prepare("SELECT title, price_centavos FROM books ORDER BY id;");
            expect(query.step() && query.text(0) == "A student's test book" && query.integer(1) == 12500,
                   "Bound text or centavos did not survive reopening");
            expect(query.step() && query.text(0) == "Committed" && !query.step(), "Commit or rollback was lost on reopen");
            auto integrity = reopened.prepare("PRAGMA foreign_key_check;");
            expect(!integrity.step(), "Foreign key violations found");
        }
        std::cout << "Database foundation passed: migration, empty startup, constraints, WAL isolation, rollback and persistence.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    // Remove only the known files created inside this test's own directory.
    if (created_directory) {
        std::error_code ignored;
        for (const auto* file : {"test.sqlite3", "test.sqlite3-shm", "test.sqlite3-wal", "test.sqlite3-journal"}) {
            std::filesystem::remove(directory / file, ignored);
        }
        std::filesystem::remove(directory, ignored);
    }
    return result;
}
