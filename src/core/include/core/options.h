// What the player asked for: the command line and the settings file (bof3.toml). Where the
// settings file lives is the app's business (SDL's per-user folder, or portable mode).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace bof3 {

struct Options {
    std::filesystem::path disc;  // `--disc PATH` or a positional .cue (a dropped file)
    std::filesystem::path config;  // `--config PATH` (overrides the default bof3.toml location)
    std::string locale;  // `--locale CODE` (loads overrides/<CODE>/ over the disc)
    std::filesystem::path override_dir;  // `--override PATH` (folder of replacement disc files)
    bool load_only = false;  // stop after loading the executable (a smoke test)
    bool list_missing = false;  // print every game function with no native body
    long dump_after = 0;  // write VRAM to dump_path after this many frames, then exit
    std::string dump_path;
    unsigned internal_res = 0;  // `--internal-res N`; 0 is PsyZ's AUTO, a VRAM dump pins 1
    bool internal_res_given = false;  // whether `--internal-res` was passed explicitly
};

// The options in `argv`; unknown arguments are ignored.
Options ParseOptions(int argc, char** argv);

struct Settings {
    std::filesystem::path disc;  // `disc = "PATH"`
    std::string locale;  // `locale = "CODE"` (loads overrides/<CODE>/ over the disc)
    std::filesystem::path override_dir;  // `override_dir = "PATH"`
    unsigned internal_res = 0;  // `internal_res = N` (0 is PsyZ's AUTO)
    unsigned window_width = 0;  // `window_width = W` (0 picks a monitor-appropriate default)
    unsigned window_height = 0;  // `window_height = H` (0 picks a monitor-appropriate default)
};

// The settings in `file`; a missing file gives the defaults, a malformed one is reported.
Settings ReadSettings(const std::filesystem::path& file);

// Saves `disc` as `disc = "..."` in `file`, preserving any other settings already there.
bool SaveDiscSetting(const std::filesystem::path& file, const std::filesystem::path& disc);

// Saves `window_width` and `window_height` in `file`, preserving any other settings there.
bool SaveWindowSize(const std::filesystem::path& file, unsigned width, unsigned height);

// The disc candidates in search order: the argument, the executable's folder, the current
// folder, the configured path.
std::vector<std::filesystem::path> DiscCandidates(const Options& options, const Settings& settings,
                                                  const std::filesystem::path& exe_dir,
                                                  const std::filesystem::path& current_dir);

// Override roots in priority order (first match wins): `--override`, `override_dir`, then
// `overrides/<locale>` under the settings folder and executable folder.
std::vector<std::filesystem::path> OverrideDirs(const Options& options, const Settings& settings,
                                                const std::filesystem::path& settings_dir,
                                                const std::filesystem::path& exe_dir);

// Effective internal resolution scale: CLI wins, else 1x during VRAM dumps, else `settings`.
unsigned EffectiveInternalRes(const Options& options, const Settings& settings);

}  // namespace bof3
