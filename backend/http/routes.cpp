#include "http/routes.hpp"
#include "assets.hpp"
#include "config.hpp"
#include "database/database.hpp"

#include <crow.h>

#include <csignal>
#include <iostream>

namespace booktimer {
namespace {

crow::response safe_response(crow::response response) {
    response.set_header("Cache-Control", "no-store");
    response.set_header("X-Content-Type-Options", "nosniff");
    return response;
}

crow::response json_response(int status, crow::json::wvalue body) {
    return safe_response(crow::response(status, std::move(body)));
}

crow::response error(int status, const char* code, const char* message) {
    return json_response(status, crow::json::wvalue{{"error", crow::json::wvalue{
        {"code", code}, {"message", message}, {"fields", crow::json::wvalue::object{}}
    }}});
}

crow::response success(const char* status) {
    return json_response(200, crow::json::wvalue{{"data", crow::json::wvalue{{"status", status}}}});
}

crow::response asset(const assets::File& file) {
    auto response = safe_response(crow::response(file.body));
    response.set_header("Content-Type", file.mime_type);
    response.set_header("Content-Security-Policy", "default-src 'none'; style-src 'self'; script-src 'self'; "
                        "base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
    return response;
}

}

void run_http_server(const Config& config) {
    crow::SimpleApp app;
    app.loglevel(crow::LogLevel::Critical).server_name("BookTimer");
#ifdef SIGBREAK
    app.signal_add(SIGBREAK);
#endif

    for (const auto& file : assets::files) {
        app.route_dynamic(file.route)([file] { return asset(file); });
    }

    CROW_ROUTE(app, "/api/health")([](const crow::request& request) {
        if (!request.body.empty()) return error(400, "BAD_REQUEST", "This endpoint does not accept a body.");
        return success("ok");
    });

    CROW_ROUTE(app, "/api/ready")([path = config.database_path](const crow::request& request) {
        if (!request.body.empty()) return error(400, "BAD_REQUEST", "This endpoint does not accept a body.");
        try {
            if (database_ready(path)) return success("ready");
        } catch (const std::exception&) {
            // Readiness failures are reported without exposing paths or SQLite diagnostics.
        }
        return error(503, "DATABASE_UNAVAILABLE", "The database is not ready.");
    });

    CROW_CATCHALL_ROUTE(app)([](crow::response& response) {
        if (response.code == 405) {
            response = error(405, "METHOD_NOT_ALLOWED", "This method is not supported for the resource.");
            response.set_header("Allow", "GET, HEAD, OPTIONS");
        } else {
            response = error(404, "NOT_FOUND", "The resource was not found.");
        }
    });
    app.exception_handler([](crow::response& response) {
        response = error(500, "INTERNAL_ERROR", "The request could not be completed.");
    });

    std::cout << "Starting BookTimer at http://127.0.0.1:" << config.port << '\n' << std::flush;
    app.bindaddr("127.0.0.1").port(config.port).concurrency(2).run();
    if (!app.is_bound()) throw std::runtime_error("BookTimer could not bind to the configured loopback port");
}

}
