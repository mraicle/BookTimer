#include "auth/security.hpp"

#include <sodium.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>

namespace booktimer::auth {
namespace {

constexpr auto operations = crypto_pwhash_OPSLIMIT_INTERACTIVE;
constexpr auto memory = crypto_pwhash_MEMLIMIT_INTERACTIVE;
constexpr std::size_t digest_size = 32;
using Bytes = std::array<unsigned char, digest_size>;

std::string hex(const Bytes& data) {
    std::array<char, digest_size * 2 + 1> text{};
    sodium_bin2hex(text.data(), text.size(), data.data(), data.size());
    return text.data();
}

// Accept canonical UTF-8 scalar values. Exclude control characters from one-line input.
std::size_t text_length(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t index = 0; index < text.size(); ++count) {
        const auto first = static_cast<unsigned char>(text[index++]);
        std::uint32_t code = first;
        unsigned tail = 0;
        if (first >= 0xC2 && first <= 0xDF) { code = first & 0x1F; tail = 1; }
        else if (first >= 0xE0 && first <= 0xEF) { code = first & 0x0F; tail = 2; }
        else if (first >= 0xF0 && first <= 0xF4) { code = first & 0x07; tail = 3; }
        else if (first >= 0x80) return 0;
        if (tail > text.size() - index) return 0;
        for (unsigned remaining = tail; remaining > 0; --remaining) {
            const auto next = static_cast<unsigned char>(text[index++]);
            if ((next & 0xC0) != 0x80) return 0;
            code = (code << 6) | (next & 0x3F);
        }
        if ((tail == 2 && code < 0x800) || (tail == 3 && code < 0x10000) ||
            code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) ||
            code < 0x20 || (code >= 0x7F && code <= 0x9F)) return 0;
    }
    return count;
}

bool ascii_alphanumeric(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

}

void initialize_security() {
    if (sodium_init() < 0) throw std::runtime_error("Could not initialize libsodium");
}

bool valid_password(std::string_view password, bool new_password) {
    if (password.size() > 1024) return false;
    const auto length = text_length(password);
    return length >= (new_password ? 15u : 1u) && length <= 256;
}

std::string password_hash(std::string_view password) {
    std::array<char, crypto_pwhash_STRBYTES> output{};
    if (crypto_pwhash_str_alg(output.data(), password.data(), password.size(), operations, memory,
                              crypto_pwhash_ALG_ARGON2ID13) != 0) {
        throw std::runtime_error("Could not hash password");
    }
    return output.data();
}

bool verify_password(const std::string& hash, std::string_view password) {
    return crypto_pwhash_str_verify(hash.c_str(), password.data(), password.size()) == 0;
}

bool needs_rehash(const std::string& hash) {
    return crypto_pwhash_str_needs_rehash(hash.c_str(), operations, memory) == 1;
}

std::string new_session_token() {
    Bytes random{};
    randombytes_buf(random.data(), random.size());
    return hex(random);
}

bool valid_token(std::string_view token) {
    return token.size() == digest_size * 2 && std::all_of(token.begin(), token.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::string token_digest(std::string_view token) {
    Bytes digest{};
    crypto_generichash(digest.data(), digest.size(), reinterpret_cast<const unsigned char*>(token.data()),
                       token.size(), nullptr, 0);
    return hex(digest);
}

std::string csrf_token(std::string_view session_token) {
    if (!valid_token(session_token)) throw std::invalid_argument("Invalid session token");
    constexpr unsigned char context[] = "BookTimer CSRF v1";
    Bytes digest{};
    // The bearer token is the secret key for this separate CSRF value.
    crypto_generichash(digest.data(), digest.size(), context, sizeof(context) - 1,
                       reinterpret_cast<const unsigned char*>(session_token.data()), session_token.size());
    return hex(digest);
}

bool csrf_matches(std::string_view supplied, std::string_view session_token) {
    if (!valid_token(supplied) || !valid_token(session_token)) return false;
    const auto expected = csrf_token(session_token);
    return sodium_memcmp(supplied.data(), expected.data(), expected.size()) == 0;
}

std::string trim(std::string_view value) {
    const auto first = value.find_first_not_of(' ');
    if (first == std::string_view::npos) return {};
    return std::string(value.substr(first, value.find_last_not_of(' ') - first + 1));
}

std::string normalize_email(std::string_view raw) {
    auto email = trim(raw);
    if (email.size() > 254) return {};
    for (auto& c : email) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto at = email.find('@');
    if (at == std::string::npos || at == 0 || at > 64 || at + 1 == email.size()) return {};
    const auto local = std::string_view(email).substr(0, at);
    constexpr std::string_view local_punctuation = ".!#$%&'*+-/=?^_`{|}~";
    if (local.front() == '.' || local.back() == '.' || local.find("..") != std::string_view::npos ||
        !std::all_of(local.begin(), local.end(), [local_punctuation](char c) {
            return ascii_alphanumeric(c) || local_punctuation.find(c) != std::string_view::npos;
        })) return {};
    auto domain = std::string_view(email).substr(at + 1);
    while (true) {
        const auto dot = domain.find('.');
        const auto label = domain.substr(0, dot);
        if (label.empty() || label.size() > 63 || !ascii_alphanumeric(label.front()) || !ascii_alphanumeric(label.back()) ||
            !std::all_of(label.begin(), label.end(), [](char c) { return ascii_alphanumeric(c) || c == '-'; })) return {};
        if (dot == std::string_view::npos) return email;
        domain.remove_prefix(dot + 1);
    }
}

bool valid_profile_text(std::string_view value, std::size_t maximum) {
    if (value.size() > maximum * 4) return false;
    const auto length = text_length(value);
    return length > 0 && length <= maximum;
}

std::int64_t now_seconds() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

}
