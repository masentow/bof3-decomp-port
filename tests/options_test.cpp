// The command line, bof3.toml (present, missing, malformed) and the disc search order.
#include "core/options.h"

#include "check.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace bof3::test {

namespace {

namespace fs = std::filesystem;

Options Parse(std::vector<std::string> args) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (std::string& arg : args) {
        argv.push_back(arg.data());
    }
    return ParseOptions(static_cast<int>(argv.size()), argv.data());
}

void CheckCommandLine() {
    const Options cue = Parse({"bof3", "/discs/Breath of Fire III (USA).cue"});
    CHECK(cue.disc == "/discs/Breath of Fire III (USA).cue");

    const Options flags = Parse({"bof3", "--disc", "/tree", "--list-missing", "--dump-vram", "90",
                                 "out.ppm", "--load-only"});
    CHECK(flags.disc == "/tree" && flags.list_missing && flags.load_only);
    CHECK(flags.dump_after == 90 && flags.dump_path == "out.ppm");
    CHECK(flags.internal_res == 1);  // a VRAM dump compares at 1x

    const Options scaled = Parse({"bof3", "--internal-res", "4", "--dump-vram", "90", "out.ppm"});
    CHECK(scaled.internal_res == 4);
    CHECK(Parse({"bof3", "--soak", "7"}).soak_seed == 7);

    const Options observed =
        Parse({"bof3", "--headless", "--seed", "3", "--frames", "600", "--until",
               "image:emi/title/game/01", "--shot", "10,20", "--vram-dump"});
    CHECK(observed.headless && observed.soak_seed == 3 && observed.frames == 600);
    CHECK(observed.until_image == "emi/title/game/01" && observed.vram_dump);
    CHECK((observed.shots == std::vector<long>{10, 20}) && observed.internal_res == 1);
    const Options diff = Parse({"bof3", "--diff", "Area_RunSetupRecord:3"});
    CHECK(diff.diff_function == "Area_RunSetupRecord" && diff.diff_nth == 3);
    CHECK(Parse({"bof3", "--diff", "Area_RunSetupRecord"}).diff_nth == 1);
    CHECK(observed.out_dir == "build/observe/run" &&
          observed.report == "build/observe/run/report.json");

    const Options none = Parse({"bof3", "notes.txt"});
    CHECK(none.disc.empty() && !none.load_only && none.dump_after == 0 && none.internal_res == 0 &&
          none.soak_seed == 0);
}

void CheckSettingsFile() {
    const fs::path folder =
        fs::temp_directory_path() / ("bof3-options-" + std::to_string(getpid()));
    fs::create_directories(folder);

    std::ofstream(folder / "good.toml") << "disc = \"/games/bof3\"\n";
    CHECK(ReadSettings(folder / "good.toml").disc == "/games/bof3");
    CHECK(ReadSettings(folder / "absent.toml").disc.empty());
    CHECK(ReadSettings({}).disc.empty());

    std::ofstream(folder / "bad.toml") << "disc = \n";
    CHECK(ReadSettings(folder / "bad.toml").disc.empty());
    fs::remove_all(folder);
}

void CheckSearchOrder() {
    Options options;
    options.disc = "/arg";
    const Settings settings{.disc = "/configured"};
    const std::vector<fs::path> want = {"/arg", "/exe", "/cwd", "/configured"};
    CHECK(DiscCandidates(options, settings, "/exe", "/cwd") == want);
}

}  // namespace

void TestOptions() {
    CheckCommandLine();
    CheckSettingsFile();
    CheckSearchOrder();
}

}  // namespace bof3::test
