#pragma once

#include "database/database.hpp"

#include <optional>

namespace booktimer::auth {

struct Profile {
    std::string full_name;
    std::string course;
    std::string year;
    std::string section;
};

struct Account {
    std::int64_t id;
    std::string role;
    std::string email;
    std::string student_id;
    Profile profile;
    std::string appearance;
};

struct Login {
    Account account;
    std::string token;
};

enum class Access { authenticated, student, management, owner };
bool permits(const Account& account, Access access);

Account register_student(const Database& db, std::string_view email, std::string_view student_id,
                         const Profile& profile, std::string_view password);
bool provision_owner(const Database& db, std::string_view email, std::string_view name,
                     std::string_view password);
std::optional<Login> login(const Database& db, std::string_view email, std::string_view password,
                           std::string_view previous_token, const std::string& dummy_hash);

// Call within an immediate transaction to keep token validation and mutations atomic.
std::optional<Account> authenticate(const Database& db, std::string_view token);
void logout(const Database& db, std::string_view token);
void revoke_user_sessions(const Database& db, std::int64_t user_id);
void update_profile(const Database& db, const Account& account);
void update_appearance(const Database& db, const Account& account);
bool change_password(const Database& db, std::string_view token, std::int64_t user_id,
                     std::string_view current, std::string_view replacement);

}
