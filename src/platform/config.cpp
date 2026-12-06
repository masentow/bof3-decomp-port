#include "platform/config.h"

#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#define TOML_EXCEPTIONS 0
#include <toml++/toml.hpp>

namespace bof3 {

namespace {

constexpr std::string_view kPortableMarker = "portable.txt";
constexpr std::string_view kSettingsFile = "bof3.toml";

std::filesystem::path ExecutableDir() {
    const char* base = SDL_GetBasePath();  // owned by SDL
    return base ? std::filesystem::path(base) : std::filesystem::path{};
}

std::filesystem::path PrefDir() {
    std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("", "bof3-port"), SDL_free);
    return pref ? std::filesystem::path(pref.get()) : std::filesystem::path{};
}

// `disc = "PATH"` from bof3.toml; a missing or malformed file leaves it empty.
std::filesystem::path ReadDiscSetting(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return {};
    toml::parse_result settings = toml::parse_file(file.string());
    if (!settings) {
        std::fprintf(stderr, "bof3: %s: %s\n", file.string().c_str(), settings.error().description().data());
        return {};
    }
    return settings["disc"].value_or(std::string{});
}

}  // namespace

Config LoadConfig(int argc, char** argv) {
    Config config;
    const std::filesystem::path exe_dir = ExecutableDir();
    std::error_code ec;
    config.portable = !exe_dir.empty() && std::filesystem::exists(exe_dir / kPortableMarker, ec);
    config.settings_dir = config.portable ? exe_dir : PrefDir();
    if (!config.settings_dir.empty()) config.disc_setting = ReadDiscSetting(config.settings_dir / kSettingsFile);

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--disc" && i + 1 < argc) {
            config.disc_arg = argv[++i];
        } else if (!arg.starts_with("-") && std::filesystem::path(arg).extension() == ".cue") {
            config.disc_arg = arg;
        }
    }
    return config;
}

std::vector<std::filesystem::path> DiscCandidates(const Config& config) {
    std::error_code ec;
    return {config.disc_arg, ExecutableDir(), std::filesystem::current_path(ec), config.disc_setting};
}

}  // namespace bof3
