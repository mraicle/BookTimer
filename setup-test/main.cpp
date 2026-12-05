#include <crow.h>
#include <sqlite3.h>

#include <memory>

int main() {
    crow::SimpleApp app;

    CROW_ROUTE(app, "/")([] {
        crow::response response(R"(<!doctype html>
<html lang="en">
<head>
    <meta charset="utf-8">
    <title>BookTimer Setup Test</title>
</head>
<body>
    <h1>Hello, BookTimer!</h1>
</body>
</html>)");
        response.set_header("Content-Type", "text/html; charset=utf-8");
        return response;
    });

    CROW_ROUTE(app, "/api/health")([] {
        return crow::json::wvalue{{"status", "ok"}};
    });

    CROW_ROUTE(app, "/api/database")([] {
        const auto failure = [] {
            return crow::response(500, crow::json::wvalue{
                {"status", "error"}, {"message", "SQLite check failed"}});
        };

        sqlite3* connection = nullptr;
        const int open_result = sqlite3_open(":memory:", &connection);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> database(
            connection, sqlite3_close);
        if (open_result != SQLITE_OK) {
            return failure();
        }

        sqlite3_stmt* query = nullptr;
        const int prepare_result = sqlite3_prepare_v2(
            database.get(), "SELECT 1", -1, &query, nullptr);
        const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
            query, sqlite3_finalize);
        if (prepare_result != SQLITE_OK || sqlite3_step(statement.get()) != SQLITE_ROW ||
            sqlite3_column_int(statement.get(), 0) != 1) {
            return failure();
        }

        return crow::response(crow::json::wvalue{
            {"status", "ok"}, {"database", "sqlite"}, {"result", 1}});
    });

    app.bindaddr("127.0.0.1").port(8080).run();
}
