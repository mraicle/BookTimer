#pragma once

#include <filesystem>
#include <string_view>

namespace booktimer::maintenance {

std::filesystem::path installation_directory();
bool uses_installation_database(const std::filesystem::path& installation, const std::filesystem::path& database);
bool restore_pending(const std::filesystem::path& installation);
bool command(std::string_view mode);
void run(const std::filesystem::path& installation, std::string_view mode);

class InstallationLock {
public:
    explicit InstallationLock(const std::filesystem::path& installation);
    ~InstallationLock();
    InstallationLock(const InstallationLock&) = delete;
    InstallationLock& operator=(const InstallationLock&) = delete;
private:
    void* handle_;
};

}
