#include "platform/config.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

namespace bof3 {

namespace {

std::filesystem::path ConfigFile() {
#if defined(_WIN32)
    if (const char* appdata = std::getenv("APPDATA")) return std::filesystem::path(appdata) / "bof3-port" / "bof3.ini";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg) / "bof3-port" / "bof3.ini";
    if (const char* home = std::getenv("HOME")) return std::filesystem::path(home) / ".config" / "bof3-port" / "bof3.ini";
#endif
    return "bof3.ini";
}

std::string_view Trim(std::string_view s) {
    auto b = s.find_first_not_of(" \t\r");
    auto e = s.find_last_not_of(" \t\r");
    return b == std::string_view::npos ? std::string_view{} : s.substr(b, e - b + 1);
}

}  // namespace

Config LoadConfig(int argc, char** argv) {
    Config cfg;
    cfg.file = ConfigFile();
    if (std::ifstream in(cfg.file); in) {
        std::string line;
        while (std::getline(in, line)) {
            std::string_view l = Trim(line);
            if (l.empty() || l.front() == '#' || l.front() == ';') continue;
            auto eq = l.find('=');
            if (eq == std::string_view::npos) continue;
            if (Trim(l.substr(0, eq)) == "disc") cfg.disc_cue = std::string(Trim(l.substr(eq + 1)));
        }
    }
    if (const char* env = std::getenv("BOF3_DISC"); env && *env) cfg.disc_cue = env;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--disc") cfg.disc_cue = argv[++i];
    }
    return cfg;
}

}  // namespace bof3
