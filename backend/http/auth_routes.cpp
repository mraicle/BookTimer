#include "http/auth_routes.hpp"
#include "auth/accounts.hpp"
#include "auth/security.hpp"
#include "config.hpp"
#include "http/responses.hpp"

#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <set>

namespace booktimer {
namespace {

using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::wvalue;
using http::error;

constexpr std::string_view cookie_name = "booktimer_session";
constexpr auto rate_window = std::chrono::seconds(60);

struct RequestError {
    int status;
    const char* code;
    const char* message;
    const char* field = "";
};

[[noreturn]] void invalid(const char* field, const char* message) {
    throw RequestError{422, "VALIDATION_ERROR", message, field};
}

[[noreturn]] void invalid_login() {
    throw RequestError{401, "INVALID_CREDENTIALS", "Email or password is incorrect."};
}

class WorkLimit {
public:
    std::unique_lock<std::mutex> acquire(std::deque<std::chrono::steady_clock::time_point>& attempts, unsigned limit) {
        {
            std::lock_guard<std::mutex> guard(count_mutex_);
            const auto now = std::chrono::steady_clock::now();
            while (!attempts.empty() && now - attempts.front() >= rate_window) attempts.pop_front();
            if (attempts.size() >= limit) {
                throw RequestError{429, "RATE_LIMITED", "Too many attempts. Try again in a minute."};
            }
            attempts.push_back(now);
        }
        std::unique_lock<std::mutex> work(work_mutex_, std::try_to_lock);
        if (!work.owns_lock()) throw RequestError{429, "AUTH_BUSY", "Authentication is busy. Try again shortly."};
        return work;
    }

    std::deque<std::chrono::steady_clock::time_point> login;
    std::deque<std::chrono::steady_clock::time_point> registration;
    std::deque<std::chrono::steady_clock::time_point> password_change;

private:
    std::mutex count_mutex_;
    std::mutex work_mutex_;
};

struct AuthContext {
    explicit AuthContext(const Config& config)
        : config(config), host(config.port == 80 ? "127.0.0.1" : "127.0.0.1:" + std::to_string(config.port)),
          origin("http://" + host), dummy_hash(auth::password_hash(auth::new_session_token())) {}

    Config config;
    std::string host;
    std::string origin;
    std::string dummy_hash;
    WorkLimit limits;
};

void check_origin(const AuthContext& state, const crow::request& request) {
    if (request.headers.count("Origin") != 1 || request.get_header_value("Origin") != state.origin) {
        throw RequestError{403, "ORIGIN_REJECTED", "Use the BookTimer origin for this request."};
    }
}

rvalue json_object(const crow::request& request, std::initializer_list<std::string_view> allowed) {
    if (request.body.size() > 8192) throw RequestError{413, "BODY_TOO_LARGE", "The request is too large."};
    auto type = request.get_header_value("Content-Type");
    if (request.headers.count("Content-Type") != 1 ||
        (type != "application/json" && type != "application/json; charset=utf-8")) {
        throw RequestError{415, "UNSUPPORTED_MEDIA_TYPE", "Send an application/json request."};
    }
    auto object = crow::json::load(request.body);
    if (!object || object.t() != crow::json::type::Object) {
        throw RequestError{400, "BAD_REQUEST", "Send a valid JSON object."};
    }
    std::set<std::string> seen;
    for (const auto& field : object.keys()) {
        if (!seen.insert(field).second) throw RequestError{400, "BAD_REQUEST", "JSON fields must be unique."};
        if (std::find(allowed.begin(), allowed.end(), field) == allowed.end()) {
            invalid("", "The request contains an unsupported field.");
        }
        if (object[field].t() != crow::json::type::String) invalid("", "All supplied fields must be strings.");
    }
    return object;
}

std::string string_field(const rvalue& body, const char* field) {
    if (!body.has(field)) invalid(field, "This field is required.");
    return std::string(body[field].s());
}

std::string profile_text(const rvalue& body, const char* field, std::size_t maximum) {
    const auto value = auth::trim(string_field(body, field));
    if (!auth::valid_profile_text(value, maximum)) invalid(field, "Enter a nonempty value within the field length limit.");
    return value;
}

std::string new_password(const rvalue& body, const char* field) {
    const auto password = string_field(body, field);
    if (!auth::valid_password(password, true)) invalid(field, "Use 15 to 256 characters of valid text, without control characters.");
    return password;
}

std::string cookie_token(const crow::request& request) {
    if (request.headers.count("Cookie") != 1) return {};
    std::string_view cookies = request.get_header_value("Cookie");
    std::string token;
    bool seen = false;
    while (!cookies.empty()) {
        const auto next = cookies.find(';');
        const auto segment = cookies.substr(0, next);
        const auto equal = segment.find('=');
        if (equal != std::string_view::npos && auth::trim(segment.substr(0, equal)) == cookie_name) {
            if (seen) return {};
            seen = true;
            token = auth::trim(segment.substr(equal + 1));
        }
        if (next == std::string_view::npos) break;
        cookies.remove_prefix(next + 1);
    }
    return auth::valid_token(token) ? token : std::string{};
}

void set_cookie(crow::response& response, std::string_view token) {
    // This build binds only to loopback HTTP. A future HTTPS deployment must add Secure.
    response.set_header("Set-Cookie", std::string(cookie_name) + "=" + std::string(token) +
        "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(token.empty() ? 0 : auth::session_lifetime));
}

struct SessionRequest {
    Database database;
    Transaction transaction;
    auth::Account account;

    SessionRequest(const Config& config, std::string_view token, auth::Access required)
        : database(config.database_path, Database::Mode::read_write), transaction(database) {
        auto found = auth::authenticate(database, token);
        if (!found) throw RequestError{401, "AUTH_REQUIRED", "Sign in to continue."};
        if (!auth::permits(*found, required)) throw RequestError{403, "FORBIDDEN", "This account cannot access that resource."};
        account = std::move(*found);
    }
};

std::string protected_token(const AuthContext& state, const crow::request& request, bool write = false) {
    if (write) check_origin(state, request);
    const auto token = cookie_token(request);
    if (token.empty()) throw RequestError{401, "AUTH_REQUIRED", "Sign in to continue."};
    if (write && (request.headers.count("X-CSRF-Token") != 1 ||
                  !auth::csrf_matches(request.get_header_value("X-CSRF-Token"), token))) {
        throw RequestError{403, "CSRF_REJECTED", "Refresh your session details and try again."};
    }
    return token;
}

const char* destination(const auth::Account& account) {
    return auth::permits(account, auth::Access::student) ? "/student/" : "/provider/";
}

wvalue account_data(const auth::Account& account) {
    wvalue data{{"id", account.id}, {"role", account.role}, {"email", account.email},
                {"fullName", account.profile.full_name}, {"appearance", account.appearance}};
    if (auth::permits(account, auth::Access::student)) {
        data["studentId"] = account.student_id;
        data["course"] = account.profile.course;
        data["yearLevel"] = account.profile.year;
        data["section"] = account.profile.section;
    }
    return data;
}

crow::response success(wvalue data, int status = 200) {
    return http::json_response(status, wvalue{{"data", std::move(data)}});
}

crow::response session_response(const auth::Account& account, std::string_view token) {
    return success(wvalue{{"account", account_data(account)}, {"destination", destination(account)},
                          {"csrfToken", auth::csrf_token(token)}});
}

crow::response register_student(AuthContext& state, const crow::request& request) {
    check_origin(state, request);
    const auto body = json_object(request, {"email", "studentId", "fullName", "course", "yearLevel", "section", "password"});
    const auto email = auth::normalize_email(string_field(body, "email"));
    if (email.empty()) invalid("email", "Enter a valid email address.");
    const auto id = profile_text(body, "studentId", 64);
    if (id.find('@') != std::string::npos) invalid("studentId", "Enter a student ID without an @ sign.");
    const auth::Profile profile{profile_text(body, "fullName", 120), profile_text(body, "course", 120),
                                profile_text(body, "yearLevel", 32), profile_text(body, "section", 64)};
    const auto password = new_password(body, "password");
    const auto work = state.limits.acquire(state.limits.registration, 10);
    Database db(state.config.database_path, Database::Mode::read_write);
    try {
        return success(wvalue{{"account", account_data(auth::register_student(db, email, id, profile, password))}}, 201);
    } catch (const SQLiteError& exception) {
        if (exception.code() == SQLITE_CONSTRAINT_UNIQUE) {
            throw RequestError{409, "ACCOUNT_CONFLICT", "An account already uses those registration details."};
        }
        throw;
    }
}

crow::response login(AuthContext& state, const crow::request& request) {
    check_origin(state, request);
    const auto body = json_object(request, {"email", "password"});
    const auto email = auth::normalize_email(string_field(body, "email"));
    const auto password = string_field(body, "password");
    const auto work = state.limits.acquire(state.limits.login, state.config.login_attempts);
    if (!auth::valid_password(password, false)) invalid_login();
    Database db(state.config.database_path, Database::Mode::read_write);
    const auto result = auth::login(db, email, password, cookie_token(request), state.dummy_hash);
    if (!result) invalid_login();
    auto response = session_response(result->account, result->token);
    set_cookie(response, result->token);
    return response;
}

crow::response me(AuthContext& state, const crow::request& request) {
    const auto token = protected_token(state, request);
    SessionRequest session(state.config, token, auth::Access::authenticated);
    session.transaction.commit();
    return session_response(session.account, token);
}

crow::response logout(AuthContext& state, const crow::request& request) {
    const auto token = protected_token(state, request, true);
    if (!request.body.empty()) throw RequestError{400, "BAD_REQUEST", "Logout does not accept a request body."};
    SessionRequest session(state.config, token, auth::Access::authenticated);
    auth::logout(session.database, token);
    session.transaction.commit();
    auto response = http::safe_response(crow::response(204));
    set_cookie(response, {});
    return response;
}

crow::response profile(AuthContext& state, const crow::request& request) {
    SessionRequest session(state.config, protected_token(state, request, true), auth::Access::authenticated);
    auto& account = session.account;
    const auto body = auth::permits(account, auth::Access::student)
        ? json_object(request, {"fullName", "course", "yearLevel", "section"}) : json_object(request, {"fullName"});
    if (body.keys().empty()) invalid("", "Supply at least one editable profile field.");
    if (body.has("fullName")) account.profile.full_name = profile_text(body, "fullName", 120);
    if (body.has("course")) account.profile.course = profile_text(body, "course", 120);
    if (body.has("yearLevel")) account.profile.year = profile_text(body, "yearLevel", 32);
    if (body.has("section")) account.profile.section = profile_text(body, "section", 64);
    auth::update_profile(session.database, account);
    session.transaction.commit();
    return success(wvalue{{"account", account_data(account)}});
}

crow::response appearance(AuthContext& state, const crow::request& request) {
    const bool write = request.method == HTTPMethod::Patch;
    SessionRequest session(state.config, protected_token(state, request, write), auth::Access::authenticated);
    if (write) {
        const auto body = json_object(request, {"appearance"});
        const auto value = string_field(body, "appearance");
        if (value != "light" && value != "dark" && value != "system") invalid("appearance", "Choose light, dark, or system.");
        session.account.appearance = value;
        auth::update_appearance(session.database, session.account);
    }
    session.transaction.commit();
    return success(wvalue{{"appearance", session.account.appearance}});
}

crow::response change_password(AuthContext& state, const crow::request& request) {
    const auto token = protected_token(state, request, true);
    const auto body = json_object(request, {"currentPassword", "newPassword"});
    const auto current = string_field(body, "currentPassword");
    const auto replacement = new_password(body, "newPassword");
    SessionRequest session(state.config, token, auth::Access::authenticated);
    session.transaction.commit();
    const auto work = state.limits.acquire(state.limits.password_change, 10);
    if (!auth::valid_password(current, false) ||
        !auth::change_password(session.database, token, session.account.id, current, replacement)) {
        throw RequestError{401, "PASSWORD_CHANGE_REJECTED", "The password could not be changed. Check the current password and session."};
    }
    auto response = http::safe_response(crow::response(204));
    set_cookie(response, {});
    return response;
}

constexpr struct Route {
    const char* path;
    HTTPMethod method;
    crow::response (*handler)(AuthContext&, const crow::request&);
} routes[] = {
    {"/api/auth/register", HTTPMethod::Post, register_student},
    {"/api/auth/login", HTTPMethod::Post, login},
    {"/api/auth/me", HTTPMethod::Get, me},
    {"/api/auth/logout", HTTPMethod::Post, logout},
    {"/api/auth/change-password", HTTPMethod::Post, change_password},
    {"/api/profile", HTTPMethod::Patch, profile},
    {"/api/profile/appearance", HTTPMethod::Get, appearance},
    {"/api/profile/appearance", HTTPMethod::Patch, appearance},
};

template <typename Handler>
auto auth_handler(std::shared_ptr<AuthContext> state, Handler handler) {
    return [state = std::move(state), handler](const crow::request& request) {
        try {
            if (request.headers.count("Host") != 1 || request.get_header_value("Host") != state->host) {
                throw RequestError{400, "INVALID_HOST", "Use the configured BookTimer loopback address."};
            }
            if ((request.method == HTTPMethod::Get || request.method == HTTPMethod::Head) && !request.body.empty()) {
                throw RequestError{400, "BAD_REQUEST", "This endpoint does not accept a body."};
            }
            return handler(*state, request);
        } catch (const RequestError& issue) {
            auto response = error(issue.status, issue.code, issue.message, issue.field);
            if (issue.status == 429) response.set_header("Retry-After", std::string_view(issue.code) == "AUTH_BUSY" ? "1" : "60");
            return response;
        }
    };
}

}

void add_auth_routes(crow::SimpleApp& app, const Config& config) {
    const auto state = std::make_shared<AuthContext>(config);
    for (const auto& route : routes) {
        app.route_dynamic(route.path).methods(route.method)(auth_handler(state, route.handler));
    }
    const auto portal = [&](const char* path, auth::Access access, const char* name) {
        app.route_dynamic(path)(auth_handler(state, [access, name](AuthContext& state, const crow::request& request) {
            SessionRequest session(state.config, protected_token(state, request), access);
            session.transaction.commit();
            return success(wvalue{{"access", name}});
        }));
    };
    portal("/student/", auth::Access::student, "student");
    portal("/provider/", auth::Access::management, "management");
    portal("/provider/staff/", auth::Access::owner, "owner");
}

const char* allowed_methods(const std::string& path) {
    if (path == "/api/profile/appearance") return "GET, HEAD, PATCH, OPTIONS";
    for (const auto& route : routes) {
        if (path == route.path && route.method == HTTPMethod::Post) return "POST, OPTIONS";
        if (path == route.path && route.method == HTTPMethod::Patch) return "PATCH, OPTIONS";
    }
    return "GET, HEAD, OPTIONS";
}

}
