// What the player asked for: the command line and the settings file (bof3.toml). Where the
// settings file lives is the app's business (SDL's per-user folder, or portable mode).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace bof3 {

struct Options {
    std::filesystem::path disc;  // `--disc PATH` or a positional .cue (a dropped file)
    bool load_only = false;  // stop after loading the executable (a smoke test)
    bool list_missing = false;  // print every game function with no native body
    long dump_after = 0;  // write VRAM to dump_path after this many frames, then exit
    std::string dump_path;
    unsigned internal_res = 0;  // `--internal-res N`; 0 is PsyZ's AUTO, a VRAM dump pins 1
    unsigned long soak_seed = 0;  // `--soak SEED`: random pad input from this seed; 0 is off
};

// The options in `argv`; unknown arguments are ignored.
Options ParseOptions(int argc, char** argv);

struct Settings {
    std::filesystem::path disc;  // `disc = "PATH"`
};

// The settings in `file`; a missing file gives the defaults, a malformed one is reported.
Settings ReadSettings(const std::filesystem::path& file);

// The disc candidates in search order: the argument, the executable's folder, the current
// folder, the configured path.
std::vector<std::filesystem::path> DiscCandidates(const Options& options, const Settings& settings,
                                                  const std::filesystem::path& exe_dir,
                                                  const std::filesystem::path& current_dir);

}  // namespace bof3
