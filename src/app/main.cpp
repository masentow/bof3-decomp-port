// The app: the port's entry. It finds and checks the user's disc, maps the PS1 address
// space, loads the executable, then runs the game's own startup (stup2's BSS clear, SYS_Main)
// natively.
#include "core/address_space.h"
#include "core/options.h"
#include "core/overlay_registry.h"
#include "core/psx_exe.h"
#include "dev/call_redirect.h"
#include "disc/disc_source.h"
#include "game/images.h"
#include "os/memory.h"
#include "sdk/cd.h"
#include "sdk/stubs.h"

#include "disc_prompt.h"
#include "input_state.h"
#include "window_state.h"
#include <psyz/audio.h>
#include <psyz/system.h>
#include <psyz/video.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

extern "C" {
void stup2(void);  // the decomp's model of the PsyQ startup: clears the executable's BSS
void SYS_Main(void);  // the game's main loop; never returns
}

namespace {

constexpr std::string_view kExePath = "SLUS_004.22";
constexpr std::string_view kSettingsFile = "bof3.toml";
constexpr std::string_view kKeybindingsFile = "keybindings.json";

// Maps RAM and the scratchpad. False when an address range is taken; the reason is logged.
bool MapAddressSpace() {
    constexpr std::uint32_t kPage = 0x1000U;  // the 1 KB scratchpad's page is mapped whole
    return bof3::os::MapFixed(bof3::kRamBase, bof3::kRamSize, "main RAM") &&
           bof3::os::MapFixed(bof3::kScratchpadBase & ~(kPage - 1), kPage, "the scratchpad");
}

// The first-run message when no candidate holds the disc.
void FirstRun(const std::filesystem::path& settings_dir) {
    std::fprintf(stderr,
                 "bof3: the game disc was not found.\n"
                 "  This port runs your own copy of Breath of Fire III (USA, %s), either:\n"
                 "    - the disc image:   bof3 \"Breath of Fire III (USA).cue\"   (or drop the "
                 ".cue on bof3)\n"
                 "    - extracted files:  a folder with SYSTEM.CNF, SLUS_004.22 and BIN/,\n"
                 "                        given with --disc FOLDER or placed beside bof3\n"
                 "  To remember it, write  disc = \"/path/to/it\"  in %s\n",
                 bof3::generated::kDiscIdentity.serial,
                 (settings_dir / kSettingsFile).string().c_str());
}

// The port's state beside the game's own memory.
struct App {
    bof3::Options options;
    bof3::Settings settings{};
    std::filesystem::path settings_file{};
    bof3::OverlayRegistry overlays{bof3::generated::kProgramImages, bof3::os::SetExecutable};
};

App* g_app;

// Runs on every way out of the game: a normal end, --dump-vram, an unserved call.
void Shutdown() {
    bof3::FlushWindowState();
    bof3::ReportStubs();
    if (const std::size_t hits = bof3::FallbackHits()) {
        std::fprintf(stderr, "bof3: %zu calls reached an image before it was installed\n", hits);
    }
    std::fflush(nullptr);
}

// Writes VRAM as a binary PPM to --dump-path and ends the process (--dump-vram).
[[noreturn]] void DumpVram() {
    constexpr std::size_t kBytesPerPixel = 3;
    int width = 0;
    int height = 0;
    unsigned char* rgb = Psyz_VideoAllocVramDump(&width, &height);
    const char* path = g_app->options.dump_path.c_str();
    std::FILE* out = rgb ? std::fopen(path, "wb") : nullptr;
    if (out) {
        const auto pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        std::fprintf(out, "P6\n%d %d\n255\n", width, height);
        std::fwrite(rgb, kBytesPerPixel, pixels, out);
        std::fclose(out);
        std::printf("bof3: VRAM %dx%d written to %s\n", width, height, path);
    } else {
        std::fprintf(stderr, "bof3: VRAM dump failed\n");
    }

    std::free(rgb);
    Shutdown();
    std::_Exit(out ? 0 : 1);
}

// Runs at the end of every VSync the game calls, on the game's thread: the CD sectors due,
// then the images the game finished loading.
void OnVSync() {
    bof3::PollWindowState();
    bof3::PollInputState();
    bof3::DeliverCdSectors();
    g_app->overlays.Refresh();

    long& frames_left = g_app->options.dump_after;
    if (frames_left <= 0) {
        return;
    }
    --frames_left;
    if (frames_left == 0) {
        DumpVram();
    }
}

// How many game functions still lack a native body, and with `list` their names.
void ReportMissingBodies(const bof3::OverlayRegistry& overlays, bool list) {
    const auto missing = overlays.MissingBodies();
    if (missing.empty()) {
        return;
    }

    std::size_t total = 0;
    for (const bof3::ProgramImage& image : bof3::generated::kProgramImages) {
        total += image.functions.size();
    }
    std::fprintf(stderr, "bof3: %zu of %zu game functions have no native body yet%s\n",
                 missing.size(), total, list ? ":" : " (--list-missing names them)");
    if (list) {
        for (const bof3::ImageFunction* f : missing) {
            std::fprintf(stderr, "  0x%08X %s\n", f->address, f->name);
        }
    }
}

// The settings file path: `--config PATH` when given, else `bof3.toml` under `dir`.
std::filesystem::path SettingsIn(const bof3::Options& options, const std::filesystem::path& dir) {
    return !options.config.empty() ? options.config : (dir.empty() ? dir : dir / kSettingsFile);
}

// Finds the disc in standard locations, or prompts interactively on first launch.
std::unique_ptr<bof3::DiscSource> LocateOrBrowse(const App& app,
                                                 const std::filesystem::path& exe_dir,
                                                 std::optional<std::filesystem::path>& browsed) {
    std::error_code ec;
    const auto candidates =
        bof3::DiscCandidates(app.options, app.settings, exe_dir, std::filesystem::current_path(ec));
    if (auto disc = bof3::LocateDisc(candidates, bof3::generated::kDiscLayout)) {
        return disc;
    }
    const bool interactive =
        !app.options.load_only && !app.options.list_missing && app.options.dump_after <= 0;
    if (!interactive) {
        return nullptr;
    }
    browsed = bof3::BrowseDiscFolder(exe_dir);
    if (!browsed) {
        return nullptr;
    }
    const std::array picked = {*browsed};
    return bof3::LocateDisc(picked, bof3::generated::kDiscLayout);
}

// The user's disc, found and checked against the release, then wrapped with any configured
// localization or asset overrides; null after explaining why not.
std::unique_ptr<bof3::DiscSource> OpenDisc(App& app, const std::filesystem::path& settings_dir) {
    std::error_code ec;
    const std::filesystem::path exe_dir = bof3::ExecutableDir();
    const std::filesystem::path settings_path = SettingsIn(app.options, settings_dir);
    app.settings = bof3::ReadSettings(settings_path);
    const std::filesystem::path preferred_dir = exe_dir.empty() ? settings_dir : exe_dir;
    app.settings_file = std::filesystem::exists(settings_path, ec)
                            ? settings_path
                            : SettingsIn(app.options, preferred_dir);
    std::optional<std::filesystem::path> browsed;
    auto disc = LocateOrBrowse(app, exe_dir, browsed);
    if (!disc) {
        if (browsed) {
            bof3::ShowDiscError("No Breath of Fire III disc (.cue or extracted files) found in:\n" +
                                browsed->string());
        }
        FirstRun(settings_dir);
        return nullptr;
    }

    if (const auto wrong = bof3::CheckIdentity(*disc, bof3::generated::kDiscIdentity)) {
        std::fprintf(stderr, "bof3: %s is not the expected disc: %s\n", disc->Describe().c_str(),
                     wrong->c_str());
        if (browsed) {
            bof3::ShowDiscError("The selected folder does not hold Breath of Fire III (USA):\n" +
                                *wrong);
        }
        return nullptr;
    }
    if (browsed) {
        if (bof3::SaveDiscSetting(app.settings_file, *browsed)) {
            std::printf("bof3: remembered disc folder in %s\n", app.settings_file.string().c_str());
        }
    }

    const auto override_dirs = bof3::OverrideDirs(app.options, app.settings, settings_dir, exe_dir);
    disc = bof3::WrapWithOverrides(std::move(disc), override_dirs, bof3::generated::kDiscLayout);
    std::printf("bof3: %s\n", disc->Describe().c_str());
    return disc;
}

// Maps the address space and loads the executable from the disc.
bool LoadExecutable(bof3::DiscSource& disc) {
    const auto file = disc.ReadFile(kExePath);
    bof3::PsxExe exe{};
    if (!file || !MapAddressSpace() || !bof3::LoadPsxExe(*file, exe)) {
        return false;
    }
    std::printf("bof3: %s loaded at 0x%08X (%u bytes), entry 0x%08X\n",
                std::string(kExePath).c_str(), exe.t_addr, exe.t_size, exe.pc0);
    return true;
}

// Runs a child PS-X EXE loaded into RAM (LOGO.EXE); skipped during --dump-vram reference runs.
void RunChildExe(std::uint32_t pc0) {
    if (g_app->options.dump_after > 0) {
        bof3::Stub("Exec (logo movie skipped)");
        return;
    }
    if (!bof3::InRam(pc0)) {
        std::fprintf(stderr, "bof3: Exec skipped invalid entry 0x%08X\n", pc0);
        return;
    }
    g_app->overlays.Refresh();
    reinterpret_cast<void (*)()>(static_cast<std::uintptr_t>(pc0))();
}

// Installs the executable's thunks, audio, CD layer, diagnostics and VSync hook.
bool PrepareToRun(App& app, bof3::DiscSource& disc) {
    app.overlays.Refresh();
    if (!bof3::AttachDisc(disc)) {
        return false;
    }
    if (!bof3::InstallCallRedirect(app.overlays, Shutdown)) {
        std::fprintf(stderr, "bof3: cannot install the call redirect on this platform\n");
        return false;
    }
    bof3::SetExecHandler(RunChildExe);
    Psyz_SetTitle("Breath of Fire III");
    if (app.options.dump_after <= 0) {
        bof3::InstallWindowState(app.settings_file, app.settings.window_width,
                                 app.settings.window_height);
        bof3::InstallInputState(app.settings_file.parent_path() / kKeybindingsFile);
    }
    Psyz_AudioInit();
    Psyz_SetVSyncCb(OnVSync);
    Psyz_VideoSetInternalResolution(bof3::EffectiveInternalRes(app.options, app.settings));
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    static App app{bof3::ParseOptions(argc, argv)};
    g_app = &app;

    const auto disc = OpenDisc(app, bof3::SettingsDir());
    if (!disc) {
        return 2;
    }
    if (!LoadExecutable(*disc)) {
        return 1;
    }

    ReportMissingBodies(app.overlays, app.options.list_missing);
    if (app.options.load_only || app.options.list_missing) {
        return 0;
    }
    if (!PrepareToRun(app, *disc)) {
        return 1;
    }

    stup2();
    bof3::SeedKernelRam();
    SYS_Main();
    Shutdown();
    return 0;
}
