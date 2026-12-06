#pragma once

#include "database/database.hpp"

#include <vector>

namespace booktimer::staff {

struct Error {
    int status;
    const char* code;
    const char* message;
};

struct Account {
    std::int64_t id;
    std::string role;
    std::string email;
    std::string name;
    std::string status;
    std::string created_at;
    std::string revoked_at;
};

struct Invitation {
    std::int64_t id;
    std::string email;
    std::string status;
    std::int64_t owner;
    std::int64_t accepted_user;
    std::string created_at;
    std::string expires_at;
    std::string accepted_at;
    std::string revoked_at;
};

struct CreatedInvitation {
    Invitation invitation;
    std::string secret;
};

struct Audit {
    std::int64_t id;
    std::int64_t actor;
    std::int64_t account;
    std::int64_t invitation;
    std::string action;
    std::string reason;
    std::string created_at;
};

template <typename Entry>
struct Page {
    std::vector<Entry> entries;
    std::int64_t total;
};

enum class Change { disable, restore, revoke };
Page<Account> list_accounts(const Database& db, std::int64_t size, std::int64_t offset);
Page<Invitation> list_invitations(const Database& db, std::int64_t now, std::string_view status,
                                  std::int64_t size, std::int64_t offset);
Page<Audit> list_audit(const Database& db, std::int64_t size, std::int64_t offset);

CreatedInvitation invite(const Database& db, std::int64_t owner, std::string_view email,
                         std::int64_t now, std::int64_t lifetime);
Invitation revoke_invitation(const Database& db, std::int64_t owner, std::int64_t id, std::int64_t now,
                             std::string_view reason);
Account change_access(const Database& db, std::int64_t owner, std::int64_t id, Change change, std::string_view reason);
bool can_activate(const Database& db, std::string_view email, std::string_view secret, std::int64_t now);
std::int64_t activate(const Database& db, std::string_view email, std::string_view secret, std::string_view name,
                      std::string_view password_hash, std::int64_t now);

}
