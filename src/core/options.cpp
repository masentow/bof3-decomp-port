// The command line and bof3.toml, parsed into Options and Settings.
#include "core/options.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#define TOML_EXCEPTIONS 0
#include <toml++/toml.hpp>

namespace bof3 {

namespace {

void PushUnique(std::vector<std::filesystem::path>& out, const std::filesystem::path& path) {
    if (!path.empty() && std::ranges::find(out, path) == out.end()) {
        out.push_back(path);
    }
}

bool ParseFlagWithValue(std::string_view arg, int& index, int argc, char** argv, Options& options) {
    if (arg == "--disc" && index + 1 < argc) {
        options.disc = argv[++index];
        return true;
    }
    if (arg == "--config" && index + 1 < argc) {
        options.config = argv[++index];
        return true;
    }
    if (arg == "--locale" && index + 1 < argc) {
        options.locale = argv[++index];
        return true;
    }
    if (arg == "--override" && index + 1 < argc) {
        options.override_dir = argv[++index];
        return true;
    }
    if (arg == "--dump-vram" && index + 2 < argc) {
        options.dump_after = std::strtol(argv[++index], nullptr, 10);
        options.dump_path = argv[++index];
        return true;
    }
    if (arg == "--internal-res" && index + 1 < argc) {
        options.internal_res = static_cast<unsigned>(std::strtoul(argv[++index], nullptr, 10));
        options.internal_res_given = true;
        return true;
    }
    return false;
}

template <typename Fn>
bool UpdateSettingsFile(const std::filesystem::path& file, Fn&& mutate) {
    if (file.empty()) {
        return false;
    }

    toml::table table;
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        if (toml::parse_result parsed = toml::parse_file(file.string())) {
            table = std::move(parsed).table();
        }
    }
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    mutate(table);

    std::ofstream out(file);
    if (!out) {
        std::fprintf(stderr, "bof3: cannot write %s\n", file.string().c_str());
        return false;
    }
    out << table << '\n';
    return static_cast<bool>(out);
}

unsigned PositiveSetting(const toml::parse_result& parsed, std::string_view key) {
    const std::int64_t raw = parsed[key].value_or<std::int64_t>(0);
    return raw > 0 ? static_cast<unsigned>(raw) : 0U;
}

}  // namespace

Options ParseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (ParseFlagWithValue(arg, i, argc, argv, options)) {
            continue;
        }
        if (arg == "--load-only") {
            options.load_only = true;
        } else if (arg == "--list-missing") {
            options.list_missing = true;
        } else if (!arg.starts_with('-') && std::filesystem::path(arg).extension() == ".cue") {
            options.disc = arg;
        }
    }

    // Comparisons against the reference run at the PS1's own resolution.
    if (options.dump_after > 0 && !options.internal_res_given) {
        options.internal_res = 1;
    }
    return options;
}

Settings ReadSettings(const std::filesystem::path& file) {
    std::error_code ec;
    if (file.empty() || !std::filesystem::exists(file, ec)) {
        return {};
    }

    toml::parse_result parsed = toml::parse_file(file.string());
    if (!parsed) {
        const std::string reason(parsed.error().description());
        std::fprintf(stderr, "bof3: %s: %s\n", file.string().c_str(), reason.c_str());
        return {};
    }
    return Settings{
        .disc = parsed["disc"].value_or(std::string{}),
        .locale = parsed["locale"].value_or(std::string{}),
        .override_dir = parsed["override_dir"].value_or(std::string{}),
        .internal_res = PositiveSetting(parsed, "internal_res"),
        .window_width = PositiveSetting(parsed, "window_width"),
        .window_height = PositiveSetting(parsed, "window_height"),
    };
}

bool SaveDiscSetting(const std::filesystem::path& file, const std::filesystem::path& disc) {
    if (disc.empty()) {
        return false;
    }
    return UpdateSettingsFile(
        file, [&](toml::table& table) { table.insert_or_assign("disc", disc.generic_string()); });
}

bool SaveWindowSize(const std::filesystem::path& file, unsigned width, unsigned height) {
    if (width == 0 || height == 0) {
        return false;
    }
    return UpdateSettingsFile(file, [&](toml::table& table) {
        table.insert_or_assign("window_width", static_cast<std::int64_t>(width));
        table.insert_or_assign("window_height", static_cast<std::int64_t>(height));
    });
}

std::vector<std::filesystem::path> DiscCandidates(const Options& options, const Settings& settings,
                                                  const std::filesystem::path& exe_dir,
                                                  const std::filesystem::path& current_dir) {
    return {options.disc, exe_dir, current_dir, settings.disc};
}

std::vector<std::filesystem::path> OverrideDirs(const Options& options, const Settings& settings,
                                                const std::filesystem::path& settings_dir,
                                                const std::filesystem::path& exe_dir) {
    std::vector<std::filesystem::path> out;
    PushUnique(out, options.override_dir);
    PushUnique(out, settings.override_dir);

    const std::string& locale = options.locale.empty() ? settings.locale : options.locale;
    if (!locale.empty()) {
        if (!settings_dir.empty()) {
            PushUnique(out, settings_dir / "overrides" / locale);
        }
        if (!exe_dir.empty()) {
            PushUnique(out, exe_dir / "overrides" / locale);
        }
    }
    return out;
}

unsigned EffectiveInternalRes(const Options& options, const Settings& settings) {
    if (options.internal_res_given) {
        return options.internal_res;
    }
    if (options.dump_after > 0) {
        return 1U;
    }
    return settings.internal_res;
}

}  // namespace bof3
