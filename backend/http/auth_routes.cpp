#include "http/auth_routes.hpp"
#include "auth/accounts.hpp"
#include "auth/security.hpp"
#include "auth/staff.hpp"
#include "config.hpp"
#include "http/request_support.hpp"

#include <chrono>
#include <deque>
#include <mutex>

namespace booktimer {
namespace {

using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::wvalue;
using http::RequestError;
using http::SessionRequest;
using http::check_origin;
using http::cookie_token;
using http::invalid;
using http::json_object;
using http::protected_token;
using http::string_field;
using http::success;

constexpr std::string_view cookie_name = "booktimer_session";
constexpr auto rate_window = std::chrono::seconds(60);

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
    std::deque<std::chrono::steady_clock::time_point> activation;

private:
    std::mutex count_mutex_;
    std::mutex work_mutex_;
};

struct AuthContext {
    explicit AuthContext(const Config& config)
        : config(config), origin(config.port), dummy_hash(auth::password_hash(auth::new_session_token())) {}

    Config config;
    http::RequestOrigin origin;
    std::string dummy_hash;
    WorkLimit limits;
};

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

void set_cookie(crow::response& response, std::string_view token) {
    // This build binds only to loopback HTTP. A future HTTPS deployment must add Secure.
    response.set_header("Set-Cookie", std::string(cookie_name) + "=" + std::string(token) +
        "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(token.empty() ? 0 : auth::session_lifetime));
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

crow::response session_response(const auth::Account& account, std::string_view token) {
    return success(wvalue{{"account", account_data(account)}, {"destination", destination(account)},
                          {"csrfToken", auth::csrf_token(token)}});
}

crow::response register_student(AuthContext& state, const crow::request& request) {
    check_origin(state.origin, request);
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
    check_origin(state.origin, request);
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
    const auto token = protected_token(state.origin, request);
    SessionRequest session(state.config, token, auth::Access::authenticated);
    session.transaction.commit();
    return session_response(session.account, token);
}

crow::response logout(AuthContext& state, const crow::request& request) {
    const auto token = protected_token(state.origin, request, true);
    if (!request.body.empty()) throw RequestError{400, "BAD_REQUEST", "Logout does not accept a request body."};
    SessionRequest session(state.config, token, auth::Access::authenticated);
    auth::logout(session.database, token);
    session.transaction.commit();
    auto response = http::safe_response(crow::response(204));
    set_cookie(response, {});
    return response;
}

crow::response profile(AuthContext& state, const crow::request& request) {
    SessionRequest session(state.config, protected_token(state.origin, request, true), auth::Access::authenticated);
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
    SessionRequest session(state.config, protected_token(state.origin, request, write), auth::Access::authenticated);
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
    const auto token = protected_token(state.origin, request, true);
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

crow::response activate_staff(AuthContext& state, const crow::request& request) {
    check_origin(state.origin, request);
    const auto body = json_object(request, {"email", "secret", "fullName", "password"});
    const auto email = auth::normalize_email(string_field(body, "email"));
    const auto secret = string_field(body, "secret");
    const auto name = profile_text(body, "fullName", 120);
    const auto password = new_password(body, "password");
    const auto work = state.limits.acquire(state.limits.activation, 20);
    Database db(state.config.database_path, Database::Mode::read_write);
    if (!staff::can_activate(db, email, secret, auth::now_seconds())) {
        throw RequestError{400, "INVITATION_INVALID", "The invitation is unavailable."};
    }
    const auto hash = auth::password_hash(password);
    Transaction transaction(db);
    try {
        const auto id = staff::activate(db, email, secret, name, hash, auth::now_seconds());
        transaction.commit();
        auto response = success(wvalue{{"account", wvalue{{"id", id}, {"role", "provider"}, {"email", email}, {"fullName", name}}}}, 201);
        response.set_header("Referrer-Policy", "no-referrer");
        return response;
    } catch (const staff::Error& issue) {
        throw RequestError{issue.status, issue.code, issue.message};
    }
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
    {"/api/auth/staff/activate", HTTPMethod::Post, activate_staff},
    {"/api/profile", HTTPMethod::Patch, profile},
    {"/api/profile/appearance", HTTPMethod::Get, appearance},
    {"/api/profile/appearance", HTTPMethod::Patch, appearance},
};

template <typename Handler>
auto auth_handler(std::shared_ptr<AuthContext> state, Handler handler) {
    return [state = std::move(state), handler](const crow::request& request) {
        return http::checked_request(state->origin, request, [&] { return handler(*state, request); });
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
            SessionRequest session(state.config, protected_token(state.origin, request), access);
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
