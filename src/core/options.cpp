// The command line and bof3.toml, parsed into Options and Settings.
#include "core/options.h"

#include <charconv>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#define TOML_EXCEPTIONS 0
#include <toml++/toml.hpp>

namespace bof3 {

namespace {

constexpr std::string_view kUntilImage = "image:";

// "10,20,30" as frame numbers.
std::vector<long> ParseFrames(std::string_view list) {
    std::vector<long> frames;
    while (!list.empty()) {
        long frame = 0;
        const auto [end, error] = std::from_chars(list.data(), list.data() + list.size(), frame);
        if (error != std::errc{}) {
            break;
        }
        frames.push_back(frame);
        list.remove_prefix(static_cast<std::size_t>(end - list.data()));
        if (!list.empty()) {
            list.remove_prefix(1);  // the comma
        }
    }
    return frames;
}

// One flag with no value: true when `arg` was it.
bool ParseSwitch(std::string_view arg, Options& options) {
    const std::pair<std::string_view, bool Options::*> switches[] = {
        {"--headless", &Options::headless},
        {"--vram-dump", &Options::vram_dump},
        {"--load-only", &Options::load_only},
        {"--list-missing", &Options::list_missing},
    };
    for (const auto& [name, flag] : switches) {
        if (arg == name) {
            options.*flag = true;
            return true;
        }
    }
    return false;
}

// One flag that takes a value (`--disc PATH`): true when `arg` was it and its value was read.
bool ParseValueFlag(std::string_view arg, const char* value, Options& options,
                    bool& internal_res_given) {
    if (arg == "--disc") {
        options.disc = value;
    } else if (arg == "--internal-res") {
        options.internal_res = static_cast<unsigned>(std::strtoul(value, nullptr, 10));
        internal_res_given = true;
    } else if (arg == "--soak" || arg == "--seed") {
        options.soak_seed = std::strtoul(value, nullptr, 10);
    } else if (arg == "--frames") {
        options.frames = std::strtol(value, nullptr, 10);
    } else if (arg == "--until" && std::string_view(value).starts_with(kUntilImage)) {
        options.until_image = std::string_view(value).substr(kUntilImage.size());
    } else if (arg == "--shot") {
        options.shots = ParseFrames(value);
    } else if (arg == "--diff") {
        const std::string_view spec = value;
        const auto colon = spec.find(':');
        options.diff_function = spec.substr(0, colon);
        if (colon != std::string_view::npos) {
            options.diff_nth = static_cast<unsigned>(std::strtoul(value + colon + 1, nullptr, 10));
        }
    } else if (arg == "--out") {
        options.out_dir = value;
    } else if (arg == "--report") {
        options.report = value;
    } else {
        return false;
    }
    return true;
}

// What one option implies for the others.
void ApplyDefaults(Options& options, bool internal_res_given) {
    // Comparisons against the reference run at the PS1's own resolution.
    if ((options.dump_after > 0 || options.headless) && !internal_res_given) {
        options.internal_res = 1;
    }
    if (options.headless && options.out_dir.empty()) {
        options.out_dir = "build/observe/run";
    }
    if (options.report.empty() && !options.out_dir.empty()) {
        options.report = options.out_dir / "report.json";
    }
}

}  // namespace

Options ParseOptions(int argc, char** argv) {
    Options options;
    bool internal_res_given = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (i + 1 < argc && ParseValueFlag(arg, argv[i + 1], options, internal_res_given)) {
            ++i;
        } else if (ParseSwitch(arg, options)) {
            continue;
        } else if (arg == "--dump-vram" && i + 2 < argc) {
            options.dump_after = std::strtol(argv[++i], nullptr, 10);
            options.dump_path = argv[++i];
        } else if (!arg.starts_with("-") && std::filesystem::path(arg).extension() == ".cue") {
            options.disc = arg;
        }
    }

    ApplyDefaults(options, internal_res_given);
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
