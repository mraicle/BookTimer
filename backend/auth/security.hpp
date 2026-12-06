#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace booktimer::auth {

inline constexpr std::int64_t session_lifetime = 86400;
inline constexpr std::int64_t inactivity_limit = 1800;

void initialize_security();
bool valid_password(std::string_view password, bool new_password);
std::string password_hash(std::string_view password);
bool verify_password(const std::string& hash, std::string_view password);
bool needs_rehash(const std::string& hash);

std::string new_session_token();
bool valid_token(std::string_view token);
std::string token_digest(std::string_view token);
std::string csrf_token(std::string_view session_token);
bool csrf_matches(std::string_view supplied, std::string_view session_token);

std::string trim(std::string_view value);
std::string normalize_email(std::string_view email);
bool valid_profile_text(std::string_view value, std::size_t maximum);
std::int64_t now_seconds();

}
