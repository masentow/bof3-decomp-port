// The port's entry: find and check the user's disc, map the PS1 address space, load the
// executable, then run the game's own startup (stup2's BSS clear, SYS_Main) natively.
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include <psyz/system.h>
#include <psyz/video.h>

#include "platform/address_space.h"
#include "platform/call_redirect.h"
#include "platform/config.h"
#include "platform/generated.h"
#include "platform/overlay_registry.h"
#include "platform/psx_exe.h"
#include "shim/cd.h"
#include "shim/stubs.h"

extern "C" {
void stup2(void);     // the decomp's model of the PsyQ startup: clears the executable's BSS
void SYS_Main(void);  // the game's main loop; never returns
}

namespace {

constexpr std::string_view kExePath = "SLUS_004.22";

struct Options {
    bool load_only = false;     // stop after loading the executable (a smoke test)
    bool list_missing = false;  // print every game function with no native body
    long dump_after = 0;        // write VRAM to dump_path after this many frames, then exit
    std::string dump_path;
};

Options ParseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--load-only") {
            options.load_only = true;
        } else if (arg == "--list-missing") {
            options.list_missing = true;
        } else if (arg == "--dump-vram" && i + 2 < argc) {
            options.dump_after = std::strtol(argv[++i], nullptr, 10);
            options.dump_path = argv[++i];
        }
    }
    return options;
}

int FirstRun(const bof3::Config& config) {
    std::fprintf(stderr,
                 "bof3: the game disc was not found.\n"
                 "  This port runs your own copy of Breath of Fire III (USA, %s), either:\n"
                 "    - the disc image:   bof3 \"Breath of Fire III (USA).cue\"   (or drop the .cue on bof3)\n"
                 "    - extracted files:  a folder with SYSTEM.CNF, SLUS_004.22 and BIN/,\n"
                 "                        given with --disc FOLDER or placed beside bof3\n"
                 "  To remember it, write  disc = \"/path/to/it\"  in %s\n",
                 bof3::generated::kDiscIdentity.serial, (config.settings_dir / "bof3.toml").string().c_str());
    return 2;
}

// The port's state beside the game's own memory.
struct App {
    Options options;
    bof3::OverlayRegistry overlays{bof3::generated::kProgramImages};
};
App* g_app;

// Runs on every way out of the game: a normal end, --dump-vram, an unserved call.
void Shutdown() {
    bof3::ReportStubs();
    if (const std::size_t hits = bof3::FallbackHits())
        std::fprintf(stderr, "bof3: %zu calls reached an image before it was installed\n", hits);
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
    if (g_app->options.dump_after > 0 && --g_app->options.dump_after == 0) DumpVram();
}

void ReportMissingBodies(const bof3::OverlayRegistry& overlays, bool list) {
    const auto missing = overlays.MissingBodies();
    if (missing.empty()) return;
    std::size_t total = 0;
    for (const bof3::ProgramImage& image : bof3::generated::kProgramImages) total += image.functions.size();
    std::fprintf(stderr, "bof3: %zu of %zu game functions have no native body yet%s\n", missing.size(), total,
                 list ? ":" : " (--list-missing names them)");
    if (list)
        for (const bof3::ImageFunction* f : missing) std::fprintf(stderr, "  0x%08X %s\n", f->address, f->name);
}

}  // namespace

int main(int argc, char** argv) {
    static App app{ParseOptions(argc, argv)};
    g_app = &app;
    const bof3::Config config = bof3::LoadConfig(argc, argv);
    const auto disc = bof3::LocateDisc(bof3::DiscCandidates(config), bof3::generated::kDiscLayout);
    if (!disc) return FirstRun(config);
    if (const auto wrong = bof3::CheckIdentity(*disc, bof3::generated::kDiscIdentity)) {
        std::fprintf(stderr, "bof3: %s is not the expected disc: %s\n", disc->Describe().c_str(), wrong->c_str());
        return 2;
    }
    std::printf("bof3: %s\n", disc->Describe().c_str());

    const auto exe_file = disc->ReadFile(kExePath);
    bof3::PsxExe exe{};
    if (!exe_file || !bof3::MapAddressSpace() || !bof3::LoadPsxExe(*exe_file, exe)) return 1;
    std::printf("bof3: %s loaded at 0x%08X (%u bytes), entry 0x%08X\n", kExePath.data(), exe.t_addr, exe.t_size,
                exe.pc0);

    ReportMissingBodies(app.overlays, app.options.list_missing);
    if (app.options.load_only || app.options.list_missing) return 0;

    app.overlays.Refresh();  // the executable's functions
    if (!bof3::AttachDisc(*disc)) return 1;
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
