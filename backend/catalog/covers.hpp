#pragma once

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace booktimer::catalog {

inline constexpr std::size_t max_cover_upload = 5'000'000;

struct InvalidCover : std::runtime_error { using std::runtime_error::runtime_error; };

std::string normalize_cover(std::string_view source);
void validate_stored_cover(std::string_view png);
std::optional<std::string> read_cover(const std::filesystem::path& root, std::string_view token);
void discard_cover(const std::filesystem::path& root, std::string_view token) noexcept;

// A staged replacement remains private until the catalog transaction commits.
class StagedCover {
public:
    StagedCover(const std::filesystem::path& root, std::string_view png);
    ~StagedCover();
    StagedCover(const StagedCover&) = delete;
    StagedCover& operator=(const StagedCover&) = delete;

    const std::string& token() const { return token_; }
    void keep() noexcept { keep_ = true; }

private:
    std::filesystem::path root_;
    std::string token_;
    bool keep_ = false;
};

}
