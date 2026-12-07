#include "http/page_routes.hpp"
#include "assets.hpp"
#include "config.hpp"
#include "http/request_support.hpp"

namespace booktimer {
namespace {

std::optional<auth::Account> page_account(const Config& config, const crow::request& request) {
    const auto token = http::cookie_token(request);
    if (token.empty()) return std::nullopt;
    Database database(config.database_path, Database::Mode::read_write);
    Transaction transaction(database);
    auto account = auth::authenticate(database, token);
    transaction.commit();
    return account;
}

const char* portal_path(const auth::Account& account) {
    return auth::permits(account, auth::Access::student) ? "/student/" : "/provider/";
}

crow::response redirect(const char* location) {
    auto response = http::safe_response(crow::response(303));
    response.set_header("Location", location);
    return response;
}

crow::response html_page(const char* body, bool cover_preview = false) {
    auto response = http::safe_response(crow::response(body));
    response.set_header("Content-Type", "text/html; charset=utf-8");
    response.set_header("Content-Security-Policy",
        std::string("default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'") +
        (cover_preview ? " blob:" : "") + "; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
    response.set_header("Referrer-Policy", "no-referrer");
    return response;
}

crow::response portal(const Config& config, const crow::request& request, auth::Access access,
                      const char* access_name, const char* body) {
    const auto account = page_account(config, request);
    // Browser navigations request HTML. Keep the JSON access check for API callers.
    const bool browser = request.get_header_value("Accept").find("text/html") != std::string::npos;
    crow::response response;
    if (!account) {
        response = browser ? redirect("/login") : http::error(401, "AUTH_REQUIRED", "Sign in to continue.");
    } else if (!auth::permits(*account, access)) {
        if (browser) {
            response = html_page("<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
                "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                "<title>BookTimer · Access denied</title><link rel=\"stylesheet\" href=\"/assets/tokens.css\">"
                "<script src=\"/assets/theme.js\"></script>"
                "<main><h1>Access denied</h1><p>This account cannot open that portal.</p>"
                "<p><a href=\"/\">Return to BookTimer</a></p></main></html>");
            response.code = 403;
        } else {
            response = http::error(403, "FORBIDDEN", "This account cannot access that resource.");
        }
    } else {
        response = browser ? html_page(body, access == auth::Access::management) : http::success(crow::json::wvalue{{"access", access_name}});
    }
    response.set_header("Vary", "Accept");
    return response;
}

}

void add_page_routes(crow::SimpleApp& app, const Config& config) {
    const http::RequestOrigin origin(config.port);
    const auto auth_page = [&](const char* path, const char* page) {
        app.route_dynamic(path)([&config, origin, page](const crow::request& request) {
            return http::checked_request(origin, request, [&] {
                const auto account = page_account(config, request);
                if (account) return redirect(portal_path(*account));
                return page ? html_page(page) : redirect("/login");
            });
        });
    };
    auth_page("/", nullptr);
    auth_page("/login", assets::login_page);
    auth_page("/register", assets::register_page);
    auth_page("/activate", assets::activate_page);

    const auto portal_page = [&](const char* path, auth::Access access, const char* name, const char* page) {
        app.route_dynamic(path)([&config, origin, access, name, page](const crow::request& request) {
            return http::checked_request(origin, request, [&] { return portal(config, request, access, name, page); });
        });
    };
    portal_page("/student/", auth::Access::student, "student", assets::student_page);
    portal_page("/provider/", auth::Access::management, "management", assets::provider_page);
}

}
