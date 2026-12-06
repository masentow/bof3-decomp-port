// Where things are: the user's settings file and the places to look for the disc.
// Settings live in the user's config folder (SDL_GetPrefPath), or beside the executable
// when a `portable.txt` marker is there.
#pragma once

#include <filesystem>
#include <vector>

namespace bof3 {

struct Config {
    std::filesystem::path settings_dir;  // saves and bof3.toml
    std::filesystem::path disc_arg;      // `--disc PATH` or a positional .cue (a dropped file)
    std::filesystem::path disc_setting;  // `disc = "PATH"` in bof3.toml
    bool portable = false;
};

Config LoadConfig(int argc, char** argv);

// The disc candidates in search order: the argument, the executable's folder, the current
// folder, the configured path.
std::vector<std::filesystem::path> DiscCandidates(const Config& config);

}  // namespace bof3
