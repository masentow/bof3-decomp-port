// User settings: a small `key = value` file in the user's config folder, overridden by
// the command line. The first slice reads only where the disc is.
#pragma once

#include <filesystem>

namespace bof3 {

struct Config {
    std::filesystem::path disc_cue;   // the user's own CUE sheet of the US disc (SLUS-00422)
    std::filesystem::path file;       // where the settings live
};

// Reads the config file (if any), then $BOF3_DISC, then `--disc PATH`; the later wins.
Config LoadConfig(int argc, char** argv);

}  // namespace bof3
