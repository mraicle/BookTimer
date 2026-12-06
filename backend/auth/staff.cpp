#include "auth/staff.hpp"
#include "auth/accounts.hpp"
#include "auth/security.hpp"
#include "notifications/notifications.hpp"

namespace booktimer::staff {
namespace {

constexpr char accounts_sql[] = "SELECT id,role,email,full_name,"
    "CASE WHEN staff_revoked_at IS NOT NULL THEN 'REVOKED' WHEN active=1 THEN 'ACTIVE' ELSE 'DISABLED' END,"
    "created_at,staff_revoked_at FROM users WHERE role IN ('provider','owner')";
constexpr char invitations_cte[] = "WITH summary AS (SELECT id,email,created_by,accepted_user_id,"
    "strftime('%Y-%m-%dT%H:%M:%SZ',created_at,'unixepoch') AS created_at,"
    "strftime('%Y-%m-%dT%H:%M:%SZ',expires_at,'unixepoch') AS expires_at,"
    "strftime('%Y-%m-%dT%H:%M:%SZ',accepted_at,'unixepoch') AS accepted_at,"
    "strftime('%Y-%m-%dT%H:%M:%SZ',revoked_at,'unixepoch') AS revoked_at,"
    "CASE WHEN accepted_at IS NOT NULL THEN 'ACCEPTED' WHEN revoked_at IS NOT NULL THEN 'REVOKED' "
    "WHEN expires_at<=?1 THEN 'EXPIRED' ELSE 'PENDING' END AS status FROM staff_invitations) ";

Account read_account(const Statement& row) {
    return {row.integer(0), row.text(1), row.text(2), row.text(3), row.text(4), row.text(5), row.text(6)};
}

Invitation read_invitation(const Statement& row) {
    return {row.integer(0), row.text(1), row.text(8), row.integer(2), row.integer(3),
            row.text(4), row.text(5), row.text(6), row.text(7)};
}

Account get_account(const Database& db, std::int64_t id) {
    auto row = db.prepare((std::string(accounts_sql) + " AND id=?1;").c_str());
    row.bind(1, id);
    if (!row.step()) throw Error{404, "NOT_FOUND", "The staff account was not found."};
    return read_account(row);
}

Invitation get_invitation(const Database& db, std::int64_t id, std::int64_t now) {
    auto row = db.prepare((std::string(invitations_cte) + "SELECT * FROM summary WHERE id=?2;").c_str());
    row.bind(1, now);
    row.bind(2, id);
    if (!row.step()) throw Error{404, "NOT_FOUND", "The invitation was not found."};
    return read_invitation(row);
}

std::int64_t record(const Database& db, std::int64_t actor, std::int64_t account, std::int64_t invitation,
                    std::string_view action, std::string_view reason = {}) {
    auto insert = db.prepare("INSERT INTO staff_access_history(actor_id,account_id,invitation_id,action,reason,created_at) "
        "VALUES(?1,NULLIF(?2,0),NULLIF(?3,0),?4,NULLIF(?5,''),strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
    insert.bind(1, actor);
    insert.bind(2, account);
    insert.bind(3, invitation);
    insert.bind(4, action);
    insert.bind(5, reason);
    if (!insert.step()) throw std::runtime_error("Could not record staff audit");
    const auto id = insert.integer(0);
    insert.step();
    return id;
}

std::string digest(std::string_view secret) {
    return auth::token_digest("staff-invite:" + std::string(secret));
}

std::optional<std::int64_t> eligible_invitation(const Database& db, std::string_view email,
                                                std::string_view secret, std::int64_t now) {
    if (!auth::valid_token(secret)) return std::nullopt;
    auto row = db.prepare("SELECT id FROM staff_invitations WHERE email=?1 AND secret_digest=?2 AND role='provider' "
        "AND expires_at>?3 AND accepted_at IS NULL AND revoked_at IS NULL "
        "AND NOT EXISTS(SELECT 1 FROM users WHERE email=?1);");
    row.bind(1, email);
    row.bind(2, digest(secret));
    row.bind(3, now);
    if (!row.step()) return std::nullopt;
    return row.integer(0);
}

}

Page<Account> list_accounts(const Database& db, std::int64_t size, std::int64_t offset) {
    auto count = db.prepare("SELECT count(*) FROM users WHERE role IN ('provider','owner');");
    if (!count.step()) throw std::runtime_error("Could not count staff");
    Page<Account> result{{}, count.integer(0)};
    auto rows = db.prepare((std::string(accounts_sql) + " ORDER BY full_name COLLATE NOCASE,id LIMIT ?1 OFFSET ?2;").c_str());
    rows.bind(1, size);
    rows.bind(2, offset);
    while (rows.step()) result.entries.push_back(read_account(rows));
    return result;
}

Page<Invitation> list_invitations(const Database& db, std::int64_t now, std::string_view status,
                                  std::int64_t size, std::int64_t offset) {
    constexpr char where[] = " FROM summary WHERE (?2='' OR status=?2)";
    auto count = db.prepare((std::string(invitations_cte) + "SELECT count(*)" + where).c_str());
    count.bind(1, now);
    count.bind(2, status);
    if (!count.step()) throw std::runtime_error("Could not count invitations");
    Page<Invitation> result{{}, count.integer(0)};
    auto rows = db.prepare((std::string(invitations_cte) + "SELECT *" + where + " ORDER BY id DESC LIMIT ?3 OFFSET ?4;").c_str());
    rows.bind(1, now);
    rows.bind(2, status);
    rows.bind(3, size);
    rows.bind(4, offset);
    while (rows.step()) result.entries.push_back(read_invitation(rows));
    return result;
}

Page<Audit> list_audit(const Database& db, std::int64_t size, std::int64_t offset) {
    auto count = db.prepare("SELECT count(*) FROM staff_access_history;");
    if (!count.step()) throw std::runtime_error("Could not count access history");
    Page<Audit> result{{}, count.integer(0)};
    auto rows = db.prepare("SELECT id,actor_id,account_id,invitation_id,action,reason,created_at "
                           "FROM staff_access_history ORDER BY id DESC LIMIT ?1 OFFSET ?2;");
    rows.bind(1, size);
    rows.bind(2, offset);
    while (rows.step()) {
        result.entries.push_back({rows.integer(0), rows.integer(1), rows.integer(2), rows.integer(3),
                                  rows.text(4), rows.text(5), rows.text(6)});
    }
    return result;
}

CreatedInvitation invite(const Database& db, std::int64_t owner, std::string_view email,
                         std::int64_t now, std::int64_t lifetime) {
    auto secret = auth::new_session_token();
    auto insert = db.prepare("INSERT INTO staff_invitations(email,role,secret_digest,created_by,created_at,expires_at) "
        "SELECT ?1,'provider',?2,?3,?4,?5 WHERE NOT EXISTS(SELECT 1 FROM users WHERE email=?1) "
        "AND NOT EXISTS(SELECT 1 FROM staff_invitations WHERE email=?1 AND expires_at>?4 "
        "AND accepted_at IS NULL AND revoked_at IS NULL) RETURNING id;");
    insert.bind(1, email);
    insert.bind(2, digest(secret));
    insert.bind(3, owner);
    insert.bind(4, now);
    insert.bind(5, now + lifetime);
    if (!insert.step()) throw Error{409, "INVITATION_CONFLICT", "An account or a pending invitation already uses that email."};
    const auto id = insert.integer(0);
    insert.step();
    record(db, owner, 0, id, "INVITED");
    return {get_invitation(db, id, now), std::move(secret)};
}

Invitation revoke_invitation(const Database& db, std::int64_t owner, std::int64_t id, std::int64_t now,
                             std::string_view reason) {
    if (get_invitation(db, id, now).status != "PENDING") {
        throw Error{409, "INVITATION_NOT_PENDING", "Only a pending invitation can be revoked."};
    }
    auto update = db.prepare("UPDATE staff_invitations SET revoked_at=?1 WHERE id=?2;");
    update.bind(1, now);
    update.bind(2, id);
    update.step();
    record(db, owner, 0, id, "INVITATION_REVOKED", reason);
    return get_invitation(db, id, now);
}

Account change_access(const Database& db, std::int64_t owner, std::int64_t id, Change change, std::string_view reason) {
    const auto account = get_account(db, id);
    const bool restore = change == Change::restore;
    if (account.status == "REVOKED" || (restore && account.status != "DISABLED") ||
        (change == Change::disable && account.status != "ACTIVE")) {
        throw Error{409, "STAFF_STATUS_CONFLICT", "That change is unavailable for the current staff status."};
    }
    if (!restore && account.role == "owner" && account.status == "ACTIVE") {
        auto other = db.prepare("SELECT 1 FROM users WHERE id<>?1 AND role='owner' AND active=1 LIMIT 1;");
        other.bind(1, id);
        if (!other.step()) throw Error{409, "LAST_ACTIVE_OWNER", "At least one active Owner is required."};
    }
    const bool revoke = change == Change::revoke;
    auto update = db.prepare("UPDATE users SET active=?1,staff_revoked_at=CASE WHEN ?2=1 THEN strftime('%Y-%m-%dT%H:%M:%fZ','now') END,"
                             "updated_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id=?3;");
    update.bind(1, static_cast<std::int64_t>(restore));
    update.bind(2, static_cast<std::int64_t>(revoke));
    update.bind(3, id);
    update.step();
    if (!restore) auth::revoke_user_sessions(db, id);
    const auto history = record(db, owner, id, 0, restore ? "RESTORED" : revoke ? "REVOKED" : "DISABLED", reason);
    const auto event = restore ? notifications::Event::staff_restored :
                       revoke ? notifications::Event::staff_revoked : notifications::Event::staff_disabled;
    notifications::account_event(db, id, event, "staff:" + std::to_string(history));
    return get_account(db, id);
}

bool can_activate(const Database& db, std::string_view email, std::string_view secret, std::int64_t now) {
    return eligible_invitation(db, email, secret, now).has_value();
}

std::int64_t activate(const Database& db, std::string_view email, std::string_view secret, std::string_view name,
                      std::string_view password_hash, std::int64_t now) {
    const auto invitation = eligible_invitation(db, email, secret, now);
    if (!invitation) throw Error{400, "INVITATION_INVALID", "The invitation is unavailable."};
    auto insert = db.prepare("INSERT INTO users(role,email,full_name,password_hash,active,created_at,updated_at) "
        "VALUES('provider',?1,?2,?3,1,strftime('%Y-%m-%dT%H:%M:%fZ','now'),strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
    insert.bind(1, email);
    insert.bind(2, name);
    insert.bind(3, password_hash);
    if (!insert.step()) throw std::runtime_error("Could not create Provider account");
    const auto id = insert.integer(0);
    insert.step();
    auto consume = db.prepare("UPDATE staff_invitations SET accepted_at=?1,accepted_user_id=?2 WHERE id=?3;");
    consume.bind(1, now);
    consume.bind(2, id);
    consume.bind(3, *invitation);
    consume.step();
    const auto event = record(db, id, id, *invitation, "INVITATION_ACCEPTED");
    notifications::account_event(db, id, notifications::Event::provider_activated, "staff:" + std::to_string(event));
    return id;
}

}
