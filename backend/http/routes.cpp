#include "http/routes.hpp"
#include "assets.hpp"
#include "config.hpp"
#include "database/database.hpp"
#include "http/auth_routes.hpp"
#include "http/catalog_routes.hpp"
#include "http/management_routes.hpp"
#include "http/order_routes.hpp"
#include "http/page_routes.hpp"
#include "http/responses.hpp"
#include "http/study_plan_routes.hpp"
#include "http/staff_routes.hpp"

#include <crow.h>

#include <csignal>
#include <iostream>

namespace booktimer {
namespace {

using http::error;
using http::json_response;
using http::safe_response;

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

    add_auth_routes(app, config);
    add_page_routes(app, config);
    add_catalog_routes(app, config);
    add_study_plan_routes(app, config);
    add_order_routes(app, config);
    add_staff_routes(app, config);
    add_notification_routes(app, config);
    add_management_routes(app, config);

    CROW_CATCHALL_ROUTE(app)([](const crow::request& request, crow::response& response) {
        if (response.code == 405) {
            response = error(405, "METHOD_NOT_ALLOWED", "This method is not supported for the resource.");
            const auto catalog_methods = catalog_allowed_methods(request.url);
            const auto plan_methods = study_plan_allowed_methods(request.url);
            const auto order_methods = order_allowed_methods(request.url);
            const auto services_methods = phase6f_allowed_methods(request.url);
            const auto methods = catalog_methods ? catalog_methods : plan_methods ? plan_methods :
                                 order_methods ? order_methods : services_methods;
            response.set_header("Allow", methods ? methods : allowed_methods(request.url));
        } else {
            response = error(404, "NOT_FOUND", "The resource was not found.");
        }
    });
    app.exception_handler([](crow::response& response) {
        response = error(500, "INTERNAL_ERROR", "The request could not be completed.");
    });

    std::cout << "Starting BookTimer at http://127.0.0.1:" << config.port << '\n' << std::flush;
    app.bindaddr("127.0.0.1").port(config.port).concurrency(3).run();
    if (!app.is_bound()) throw std::runtime_error("BookTimer could not bind to the configured loopback port");
}

}
