// The command line, bof3.toml (present, missing, malformed), keybindings.json and search order.
#include "core/keybindings.h"
#include "core/options.h"

#include "check.h"

#include <cstddef>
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

    const Options flags = Parse({"bof3", "--disc", "/tree", "--config", "/cfg/bof3.toml",
                                 "--locale", "es", "--override", "/mods/es", "--list-missing",
                                 "--dump-vram", "90", "out.ppm", "--load-only"});
    CHECK(flags.disc == "/tree" && flags.config == "/cfg/bof3.toml" && flags.locale == "es");
    CHECK(flags.override_dir == "/mods/es" && flags.list_missing && flags.load_only);
    CHECK(flags.dump_after == 90 && flags.dump_path == "out.ppm");
    CHECK(flags.internal_res == 1 && !flags.internal_res_given);  // a VRAM dump compares at 1x

    const Options scaled = Parse({"bof3", "--internal-res", "4", "--dump-vram", "90", "out.ppm"});
    CHECK(scaled.internal_res == 4 && scaled.internal_res_given);

    const Options none = Parse({"bof3", "notes.txt"});
    CHECK(none.disc.empty() && none.locale.empty() && none.override_dir.empty());
    CHECK(!none.load_only && none.dump_after == 0 && none.internal_res == 0);
}

void CheckSettingsFile() {
    const fs::path folder =
        fs::temp_directory_path() / ("bof3-options-" + std::to_string(getpid()));
    fs::create_directories(folder);

    std::ofstream(folder / "good.toml") << "disc = \"/games/bof3\"\n"
                                        << "locale = \"fr\"\n"
                                        << "override_dir = \"/mods/custom\"\n"
                                        << "internal_res = 2\n"
                                        << "window_width = 960\n"
                                        << "window_height = 720\n";
    const Settings good = ReadSettings(folder / "good.toml");
    CHECK(good.disc == "/games/bof3" && good.locale == "fr");
    CHECK(good.override_dir == "/mods/custom" && good.internal_res == 2);
    CHECK(good.window_width == 960 && good.window_height == 720);
    CHECK(ReadSettings(folder / "absent.toml").disc.empty());
    CHECK(ReadSettings({}).disc.empty());

    std::ofstream(folder / "bad.toml") << "disc = \n";
    CHECK(ReadSettings(folder / "bad.toml").disc.empty());

    const fs::path cached = folder / "cached.toml";
    CHECK(SaveDiscSetting(cached, "/discs/bof3"));
    CHECK(ReadSettings(cached).disc == "/discs/bof3");
    CHECK(SaveWindowSize(cached, 800, 600));
    const Settings resized = ReadSettings(cached);
    CHECK(resized.disc == "/discs/bof3" && resized.window_width == 800 &&
          resized.window_height == 600);
    CHECK(SaveDiscSetting(folder / "good.toml", "/discs/updated"));
    const Settings updated = ReadSettings(folder / "good.toml");
    CHECK(updated.disc == "/discs/updated" && updated.locale == "fr" && updated.internal_res == 2 &&
          updated.window_width == 960 && updated.window_height == 720);
    fs::remove_all(folder);
}

void CheckSearchOrder() {
    Options options;
    options.disc = "/arg";
    options.locale = "ja";
    options.override_dir = "/cli-ov";
    const Settings settings{
        .disc = "/configured", .locale = "es", .override_dir = "/cfg-ov", .internal_res = 3};
    const std::vector<fs::path> want = {"/arg", "/exe", "/cwd", "/configured"};
    CHECK(DiscCandidates(options, settings, "/exe", "/cwd") == want);

    const std::vector<fs::path> want_ov = {"/cli-ov", "/cfg-ov",
                                           fs::path("/cfg") / "overrides" / "ja",
                                           fs::path("/exe") / "overrides" / "ja"};
    CHECK(OverrideDirs(options, settings, "/cfg", "/exe") == want_ov);
    CHECK(EffectiveInternalRes(options, settings) == 3);

    options.dump_after = 60;
    CHECK(EffectiveInternalRes(options, settings) == 1);
    options.internal_res = 4;
    options.internal_res_given = true;
    CHECK(EffectiveInternalRes(options, settings) == 4);
}

void CheckKeybindings() {
    const Keybindings defaults = DefaultKeybindings();
    CHECK(defaults.keys[static_cast<std::size_t>(PadButton::Cross)] ==
          std::vector<std::string>{"X"});
    CHECK(defaults.keys[static_cast<std::size_t>(PadButton::Start)] ==
          std::vector<std::string>{"Return"});

    const std::string text = FormatKeybindingsJson(defaults);
    Keybindings roundtrip;
    std::string error;
    CHECK(ParseKeybindingsJson(text, roundtrip, error));
    CHECK(roundtrip.keys == defaults.keys);

    Keybindings custom;
    CHECK(ParseKeybindingsJson(R"({"bindings":{"cross":["Space","J"],"start":"Enter","l3":[]}})",
                               custom, error));
    CHECK(custom.keys[static_cast<std::size_t>(PadButton::Cross)] ==
          (std::vector<std::string>{"Space", "J"}));
    CHECK(custom.keys[static_cast<std::size_t>(PadButton::Start)] ==
          std::vector<std::string>{"Enter"});
    CHECK(custom.keys[static_cast<std::size_t>(PadButton::L3)].empty());
    CHECK(custom.keys[static_cast<std::size_t>(PadButton::Up)] == std::vector<std::string>{"Up"});

    CHECK(!ParseKeybindingsJson("{bad", custom, error));

    const fs::path folder = fs::temp_directory_path() / ("bof3-keys-" + std::to_string(getpid()));
    const fs::path file = folder / "keybindings.json";
    CHECK(WriteDefaultKeybindingsIfMissing(file));
    CHECK(LoadKeybindingsFile(file, roundtrip, error));
    CHECK(roundtrip.keys == defaults.keys);
    fs::remove_all(folder);
}

}  // namespace

void TestOptions() {
    CheckCommandLine();
    CheckSettingsFile();
    CheckSearchOrder();
    CheckKeybindings();
}

}  // namespace bof3::test
