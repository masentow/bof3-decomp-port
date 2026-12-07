// The command line and bof3.toml, parsed into Options and Settings.
#include "core/options.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <vector>

#define TOML_EXCEPTIONS 0
#include <toml++/toml.hpp>

namespace bof3 {

namespace {

// One flag that takes a value (`--disc PATH`): true when `arg` was it and its value was read.
bool ParseValueFlag(std::string_view arg, const char* value, Options& options,
                    bool& internal_res_given) {
    if (arg == "--disc") {
        options.disc = value;
    } else if (arg == "--internal-res") {
        options.internal_res = static_cast<unsigned>(std::strtoul(value, nullptr, 10));
        internal_res_given = true;
    } else if (arg == "--soak") {
        options.soak_seed = std::strtoul(value, nullptr, 10);
    } else {
        return false;
    }
    return true;
}

}  // namespace

Options ParseOptions(int argc, char** argv) {
    Options options;
    bool internal_res_given = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (i + 1 < argc && ParseValueFlag(arg, argv[i + 1], options, internal_res_given)) {
            ++i;
        } else if (arg == "--load-only") {
            options.load_only = true;
        } else if (arg == "--list-missing") {
            options.list_missing = true;
        } else if (arg == "--dump-vram" && i + 2 < argc) {
            options.dump_after = std::strtol(argv[++i], nullptr, 10);
            options.dump_path = argv[++i];
        } else if (!arg.starts_with("-") && std::filesystem::path(arg).extension() == ".cue") {
            options.disc = arg;
        }
    }

    // Comparisons against the reference run at the PS1's own resolution.
    if (options.dump_after > 0 && !internal_res_given) {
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
    return Settings{.disc = parsed["disc"].value_or(std::string{})};
}

std::vector<std::filesystem::path> DiscCandidates(const Options& options, const Settings& settings,
                                                  const std::filesystem::path& exe_dir,
                                                  const std::filesystem::path& current_dir) {
    return {options.disc, exe_dir, current_dir, settings.disc};
}

}  // namespace bof3
