#include "ui.hpp"

#include <filesystem>
#include <iostream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
namespace fs = std::filesystem;

fs::path installation(const fs::path& invoked) {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) return fs::path(buffer.substr(0, length)).parent_path();
#elif defined(__linux__)
    std::error_code error;
    const auto binary = fs::read_symlink("/proc/self/exe", error);
    if (!error) return binary.parent_path();
#endif
    return fs::absolute(invoked).parent_path();
}

void usage() {
    std::cout << "BookTimer Console Edition\n"
                 "Usage: booktimer-console [--db PATH] [--setup-provider] [--demo-data]\n"
                 "                         [--demo-date YYYY-MM-DD] [--reduced-motion] [--ascii]\n";
}

template<class Character>
int run(int argc, Character** argv) {
    booktimer::StoreOptions options;
    bool reduced = false;
    bool ascii = false;
    for (int i = 1; i < argc; ++i) {
        const auto option = fs::path(argv[i]).string();
        if (option == "--reduced-motion") reduced = true;
        else if (option == "--ascii") ascii = true;
        else if (option == "--setup-provider") options.setup_provider = true;
        else if (option == "--demo-data") options.demo_data = true;
        else if (option == "--db" && i + 1 < argc && argv[i + 1][0] != 0) options.path = fs::path(argv[++i]);
        else if (option == "--demo-date" && i + 1 < argc) {
            options.demo_date = booktimer::parse_date(fs::path(argv[++i]).string());
            if (!options.demo_date) {
                std::cerr << "Enter a valid --demo-date as YYYY-MM-DD.\n";
                return 2;
            }
        } else if (option == "--help" || option == "-h") {
            usage();
            return 0;
        } else {
            std::cerr << "Invalid option or missing option value. Use --help for usage.\n";
            return 2;
        }
    }
    if (options.path.empty())
        options.path = installation(fs::path(argv[0])) / "console-data" /
                       (options.demo_data ? "booktimer-console-demo.sqlite3" : "booktimer-console.sqlite3");
    options.path = fs::weakly_canonical(fs::absolute(options.path));
    auto terminal = ftxui::App::Fullscreen();
    terminal.TrackMouse();
    auto console = std::make_shared<booktimer::Console>(terminal, std::move(options), reduced, ascii);
    terminal.Loop(console);
    console.reset();
    return 0;
}

}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try { return run(argc, argv); }
    catch (const std::exception&) {
        std::cerr << "BookTimer could not start. Check the database path and terminal.\n";
        return 1;
    }
}
