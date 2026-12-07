// The app: the port's entry. It finds and checks the user's disc, maps the PS1 address
// space, loads the executable, then runs the game's own startup (stup2's BSS clear, SYS_Main)
// natively.
#include "core/address_space.h"
#include "core/options.h"
#include "core/overlay_registry.h"
#include "core/psx_exe.h"
#include "dev/call_redirect.h"
#include "game/images.h"
#include "os/memory.h"
#include "sdk/cd.h"
#include "sdk/stubs.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <psyz/system.h>
#include <psyz/video.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

extern "C" {
void stup2(void);  // the decomp's model of the PsyQ startup: clears the executable's BSS
void SYS_Main(void);  // the game's main loop; never returns
}

namespace {

constexpr std::string_view kExePath = "SLUS_004.22";

constexpr std::string_view kPortableMarker = "portable.txt";
constexpr std::string_view kSettingsFile = "bof3.toml";

std::filesystem::path ExecutableDir() {
    const char* base = SDL_GetBasePath();  // owned by SDL
    return base ? std::filesystem::path(base) : std::filesystem::path{};
}

// Settings and saves live in the user's folder, or beside the executable with a
// `portable.txt` marker there.
std::filesystem::path SettingsDir() {
    std::error_code ec;
    const std::filesystem::path exe_dir = ExecutableDir();
    if (!exe_dir.empty() && std::filesystem::exists(exe_dir / kPortableMarker, ec)) {
        return exe_dir;
    }
    std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("", "bof3-port"), SDL_free);
    return pref ? std::filesystem::path(pref.get()) : std::filesystem::path{};
}

// Maps RAM and the scratchpad. False when an address range is taken; the reason is logged.
bool MapAddressSpace() {
    constexpr std::uint32_t kPage = 0x1000u;  // the 1 KB scratchpad's page is mapped whole
    return bof3::os::MapFixed(bof3::kRamBase, bof3::kRamSize, "main RAM") &&
           bof3::os::MapFixed(bof3::kScratchpadBase & ~(kPage - 1), kPage, "the scratchpad");
}

int FirstRun(const std::filesystem::path& settings_dir) {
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
    return 2;
}

// The port's state beside the game's own memory.
struct App {
    bof3::Options options;
    bof3::OverlayRegistry overlays{bof3::generated::kProgramImages, bof3::os::SetExecutable};
};

App* g_app;

// Runs on every way out of the game: a normal end, --dump-vram, an unserved call.
void Shutdown() {
    bof3::ReportStubs();
    if (const std::size_t hits = bof3::FallbackHits()) {
        std::fprintf(stderr, "bof3: %zu calls reached an image before it was installed\n", hits);
    }
    std::fflush(nullptr);
}

void DumpVram() {
    int w = 0, h = 0;
    unsigned char* rgb = Psyz_VideoAllocVramDump(&w, &h);
    std::FILE* out = rgb ? std::fopen(g_app->options.dump_path.c_str(), "wb") : nullptr;
    if (out) {
        std::fprintf(out, "P6\n%d %d\n255\n", w, h);
        std::fwrite(rgb, 3, static_cast<std::size_t>(w) * h, out);
        std::fclose(out);
        std::printf("bof3: VRAM %dx%d written to %s\n", w, h, g_app->options.dump_path.c_str());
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
    bof3::DeliverCdSectors();
    g_app->overlays.Refresh();
    if (g_app->options.dump_after > 0 && --g_app->options.dump_after == 0) {
        DumpVram();
    }
}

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

}  // namespace

int main(int argc, char** argv) {
    static App app{bof3::ParseOptions(argc, argv)};
    g_app = &app;
    const std::filesystem::path settings_dir = SettingsDir();
    const bof3::Settings settings =
        bof3::ReadSettings(settings_dir.empty() ? settings_dir : settings_dir / kSettingsFile);
    std::error_code ec;
    const auto disc = bof3::LocateDisc(bof3::DiscCandidates(app.options, settings, ExecutableDir(),
                                                            std::filesystem::current_path(ec)),
                                       bof3::generated::kDiscLayout);
    if (!disc) {
        return FirstRun(settings_dir);
    }
    if (const auto wrong = bof3::CheckIdentity(*disc, bof3::generated::kDiscIdentity)) {
        std::fprintf(stderr, "bof3: %s is not the expected disc: %s\n", disc->Describe().c_str(),
                     wrong->c_str());
        return 2;
    }
    std::printf("bof3: %s\n", disc->Describe().c_str());

    const auto exe_file = disc->ReadFile(kExePath);
    bof3::PsxExe exe{};
    if (!exe_file || !MapAddressSpace() || !bof3::LoadPsxExe(*exe_file, exe)) {
        return 1;
    }
    std::printf("bof3: %s loaded at 0x%08X (%u bytes), entry 0x%08X\n", kExePath.data(), exe.t_addr,
                exe.t_size, exe.pc0);

    ReportMissingBodies(app.overlays, app.options.list_missing);
    if (app.options.load_only || app.options.list_missing) {
        return 0;
    }

    app.overlays.Refresh();  // the executable's functions
    if (!bof3::AttachDisc(*disc)) {
        return 1;
    }
    if (!bof3::InstallCallRedirect(app.overlays, Shutdown)) {
        std::fprintf(stderr, "bof3: cannot install the call redirect on this platform\n");
        return 1;
    }
    Psyz_SetVSyncCb(OnVSync);

    stup2();
    bof3::SeedKernelRam();
    SYS_Main();
    Shutdown();
    return 0;
}
