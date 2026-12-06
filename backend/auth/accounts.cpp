#include "auth/accounts.hpp"
#include "auth/security.hpp"
#include "notifications/notifications.hpp"

namespace booktimer::auth {
namespace {

struct Credentials {
    std::int64_t id;
    std::string hash;
    bool active;
};

std::optional<Credentials> credentials(Statement query) {
    if (!query.step()) return std::nullopt;
    return Credentials{query.integer(0), query.text(1), query.integer(2) == 1};
}

std::optional<Credentials> by_id(const Database& db, std::int64_t id) {
    auto query = db.prepare("SELECT id, password_hash, active FROM users WHERE id = ?1;");
    query.bind(1, id);
    return credentials(std::move(query));
}

Account load_account(const Database& db, std::int64_t id) {
    auto query = db.prepare("SELECT id, role, email, student_id, full_name, course, year_level, section, appearance "
                            "FROM users WHERE id = ?1;");
    query.bind(1, id);
    if (!query.step()) throw std::runtime_error("Could not load account");
    return {query.integer(0), query.text(1), query.text(2), query.text(3),
            {query.text(4), query.text(5), query.text(6), query.text(7)}, query.text(8)};
}

void store_password(const Database& db, std::int64_t id, std::string_view hash) {
    auto update = db.prepare("UPDATE users SET password_hash = ?1, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE id = ?2;");
    update.bind(1, hash);
    update.bind(2, id);
    update.step();
}

std::int64_t audit(const Database& db, std::int64_t id, std::string_view event) {
    auto insert = db.prepare("INSERT INTO security_audit(user_id, event_type, created_at) "
                             "VALUES (?1, ?2, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING id;");
    insert.bind(1, id);
    insert.bind(2, event);
    if (!insert.step()) throw std::runtime_error("Could not record security audit");
    const auto audit_id = insert.integer(0);
    insert.step();
    return audit_id;
}

}

bool permits(const Account& account, Access access) {
    switch (access) {
        case Access::authenticated: return true;
        case Access::student: return account.role == "student";
        case Access::management: return account.role == "provider" || account.role == "owner";
        case Access::owner: return account.role == "owner";
    }
    return false;
}

Account register_student(const Database& db, std::string_view email, std::string_view student_id,
                         const Profile& profile, std::string_view password) {
    const auto hash = password_hash(password);
    Transaction transaction(db);
    std::int64_t id;
    {
        auto insert = db.prepare("INSERT INTO users(role, student_id, email, full_name, course, year_level, section, "
                                 "password_hash, active, created_at, updated_at) VALUES "
                                 "('student', ?1, ?2, ?3, ?4, ?5, ?6, ?7, 1, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), "
                                 "strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING id;");
        insert.bind(1, student_id);
        insert.bind(2, email);
        insert.bind(3, profile.full_name);
        insert.bind(4, profile.course);
        insert.bind(5, profile.year);
        insert.bind(6, profile.section);
        insert.bind(7, hash);
        if (!insert.step()) throw std::runtime_error("Could not create student");
        id = insert.integer(0);
        insert.step();
    }
    auto account = load_account(db, id);
    transaction.commit();
    return account;
}

bool provision_owner(const Database& db, std::string_view email, std::string_view name, std::string_view password) {
    const auto normalized = normalize_email(email);
    if (normalized.empty() || !valid_profile_text(name, 120) || !valid_password(password, true)) {
        throw std::invalid_argument("Invalid Owner details");
    }
    const auto hash = password_hash(password);
    Transaction transaction(db);
    if (db.prepare("SELECT 1 FROM users WHERE role = 'owner' LIMIT 1;").step()) return false;
    std::int64_t id;
    {
        auto insert = db.prepare("INSERT INTO users(role, email, full_name, password_hash, active, created_at, updated_at) "
                                 "VALUES ('owner', ?1, ?2, ?3, 1, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), "
                                 "strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING id;");
        insert.bind(1, normalized);
        insert.bind(2, name);
        insert.bind(3, hash);
        if (!insert.step()) throw std::runtime_error("Could not create Owner");
        id = insert.integer(0);
        insert.step();
    }
    audit(db, id, "INITIAL_OWNER_PROVISIONED");
    transaction.commit();
    return true;
}

std::optional<Login> login(const Database& db, std::string_view email, std::string_view password,
                           std::string_view previous_token, const std::string& dummy_hash) {
    auto query = db.prepare("SELECT id, password_hash, active FROM users WHERE email = ?1;");
    query.bind(1, email);
    const auto found = credentials(std::move(query));
    const auto& hash = found ? found->hash : dummy_hash;
    const bool matches = verify_password(hash, password);
    if (!matches || !found || !found->active) return std::nullopt;
    const auto updated_hash = needs_rehash(hash) ? password_hash(password) : std::string{};
    auto token = new_session_token();

    Transaction transaction(db);
    const auto current = by_id(db, found->id);
    if (!current || !current->active || current->hash != hash) return std::nullopt;
    if (!updated_hash.empty()) store_password(db, found->id, updated_hash);
    logout(db, previous_token);
    auto insert = db.prepare("INSERT INTO sessions(token_hash, user_id, created_at, last_seen_at, expires_at) "
                             "VALUES (?1, ?2, ?3, ?3, ?4);");
    const auto now = now_seconds();
    insert.bind(1, token_digest(token));
    insert.bind(2, found->id);
    insert.bind(3, now);
    insert.bind(4, now + session_lifetime);
    insert.step();
    auto account = load_account(db, found->id);
    transaction.commit();
    return Login{std::move(account), std::move(token)};
}

std::optional<Account> authenticate(const Database& db, std::string_view token) {
    if (!valid_token(token)) return std::nullopt;
    auto touch = db.prepare("UPDATE sessions SET last_seen_at = max(last_seen_at, ?2) WHERE token_hash = ?1 "
                            "AND revoked_at IS NULL AND created_at <= ?2 AND expires_at > ?2 AND last_seen_at > ?3 "
                            "AND EXISTS (SELECT 1 FROM users WHERE users.id = sessions.user_id AND users.active = 1) "
                            "RETURNING user_id;");
    const auto now = now_seconds();
    touch.bind(1, token_digest(token));
    touch.bind(2, now);
    touch.bind(3, now - inactivity_limit);
    if (!touch.step()) return std::nullopt;
    const auto id = touch.integer(0);
    touch.step();
    return load_account(db, id);
}

void logout(const Database& db, std::string_view token) {
    if (!valid_token(token)) return;
    auto update = db.prepare("UPDATE sessions SET revoked_at = ?1 WHERE token_hash = ?2 AND revoked_at IS NULL;");
    update.bind(1, now_seconds());
    update.bind(2, token_digest(token));
    update.step();
}

void revoke_user_sessions(const Database& db, std::int64_t user_id) {
    auto update = db.prepare("UPDATE sessions SET revoked_at = ?1 WHERE user_id = ?2 AND revoked_at IS NULL;");
    update.bind(1, now_seconds());
    update.bind(2, user_id);
    update.step();
}

void update_profile(const Database& db, const Account& account) {
    const bool student = permits(account, Access::student);
    auto update = db.prepare(student ? "UPDATE users SET full_name = ?1, course = ?2, year_level = ?3, section = ?4, "
                                      "updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE id = ?5;"
                                    : "UPDATE users SET full_name = ?1, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE id = ?2;");
    update.bind(1, account.profile.full_name);
    if (student) {
        update.bind(2, account.profile.course);
        update.bind(3, account.profile.year);
        update.bind(4, account.profile.section);
    }
    update.bind(student ? 5 : 2, account.id);
    update.step();
}

void update_appearance(const Database& db, const Account& account) {
    auto update = db.prepare("UPDATE users SET appearance = ?1, updated_at = strftime('%Y-%m-%dT%H:%M:%SZ', 'now') WHERE id = ?2;");
    update.bind(1, account.appearance);
    update.bind(2, account.id);
    update.step();
}

bool change_password(const Database& db, std::string_view token, std::int64_t user_id,
                     std::string_view current, std::string_view replacement) {
    const auto credentials = by_id(db, user_id);
    if (!credentials || !credentials->active || !verify_password(credentials->hash, current)) return false;
    const auto replacement_hash = password_hash(replacement);
    Transaction transaction(db);
    const auto account = authenticate(db, token);
    const auto latest = by_id(db, user_id);
    if (!account || account->id != user_id || !latest || latest->hash != credentials->hash) return false;
    store_password(db, user_id, replacement_hash);
    revoke_user_sessions(db, user_id);
    const auto event = audit(db, user_id, "PASSWORD_CHANGED");
    notifications::account_event(db, user_id, notifications::Event::password_changed, "security:" + std::to_string(event));
    transaction.commit();
    return true;
}

}
