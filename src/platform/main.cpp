// The port's entry: map the PS1 address space, load the executable from the user's disc,
// then run the game's own startup (stup2's BSS clear, SYS_Main) natively.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <psyz/cd.h>
#include <psyz/system.h>
#include <psyz/video.h>

#include "platform/address_space.h"
#include "platform/config.h"
#include "platform/disc.h"
#include "platform/dispatch.h"
#include "platform/psx_exe.h"
#include "shim/cd.h"

extern "C" {
void stup2(void);     // the decomp's model of the PsyQ startup: clears the executable's BSS
void SYS_Main(void);  // the game's main loop; never returns
}

namespace {

constexpr const char* kExePath = "SLUS_004.22";

int MissingDisc(const bof3::Config& cfg) {
    std::fprintf(stderr,
                 "bof3: no disc image.\n"
                 "  This port needs your own dump of Breath of Fire III (USA, SLUS-00422) as a CUE sheet\n"
                 "  with its BIN tracks. Point to it with one of:\n"
                 "    bof3 --disc \"/path/to/Breath of Fire III (USA).cue\"\n"
                 "    BOF3_DISC=/path/to/game.cue bof3\n"
                 "    disc = /path/to/game.cue   (in %s)\n",
                 cfg.file.string().c_str());
    return 2;
}

bool HasFlag(int argc, char** argv, const char* flag) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0) return true;
    return false;
}

const char* FlagValue(int argc, char** argv, const char* flag) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0) return argv[i + 1];
    return nullptr;
}

// `--dump-vram FRAMES PATH`: after FRAMES vsyncs, write all of VRAM as a PPM and exit.
// Lets a script check what the game drew without a display.
long g_dump_after = -1;
std::string g_dump_path;

void DumpVram() {
    int w = 0, h = 0;
    unsigned char* rgb = Psyz_VideoAllocVramDump(&w, &h);
    std::FILE* out = rgb ? std::fopen(g_dump_path.c_str(), "wb") : nullptr;
    if (out) {
        std::fprintf(out, "P6\n%d %d\n255\n", w, h);
        std::fwrite(rgb, 3, static_cast<std::size_t>(w) * h, out);
        std::fclose(out);
        std::printf("bof3: VRAM %dx%d written to %s\n", w, h, g_dump_path.c_str());
    } else {
        std::fprintf(stderr, "bof3: VRAM dump failed\n");
    }
    std::free(rgb);
    std::fflush(nullptr);
    std::_Exit(out ? 0 : 1);
}

// Runs at the end of every VSync the game calls, on the game's thread.
void OnVSync() {
    bof3::DeliverCdSectors();
    if (g_dump_after > 0 && --g_dump_after == 0) DumpVram();
}

}  // namespace

int main(int argc, char** argv) {
    bof3::Config cfg = bof3::LoadConfig(argc, argv);
    if (cfg.disc_cue.empty()) return MissingDisc(cfg);

    bof3::Disc disc;
    if (!disc.Open(cfg.disc_cue)) {
        std::fprintf(stderr, "bof3: cannot open the disc image %s\n", cfg.disc_cue.string().c_str());
        return MissingDisc(cfg);
    }
    auto exe_file = disc.ReadFile(kExePath);
    if (!exe_file) {
        std::fprintf(stderr, "bof3: %s is not on the disc; is this the US release (SLUS-00422)?\n", kExePath);
        return 2;
    }

    if (!bof3::MapAddressSpace()) return 1;
    bof3::PsxExe exe{};
    if (!bof3::LoadPsxExe(*exe_file, exe)) return 1;
    std::printf("bof3: %s loaded at 0x%08X (%u bytes), entry 0x%08X\n", kExePath, exe.t_addr, exe.t_size, exe.pc0);
    if (HasFlag(argc, argv, "--load-only")) return 0;

    if (Psyz_CdSetDiskPath(cfg.disc_cue.string().c_str()) != 0) {
        std::fprintf(stderr, "bof3: PsyZ cannot read the CUE sheet %s\n", cfg.disc_cue.string().c_str());
        return 1;
    }
    if (const char* frames = FlagValue(argc, argv, "--dump-vram"); frames && FlagValue(argc, argv, frames)) {
        g_dump_after = std::strtol(frames, nullptr, 10);
        g_dump_path = FlagValue(argc, argv, frames);
    }
    Psyz_SetVSyncCb(OnVSync);
    if (!bof3::InstallDispatcher()) std::fprintf(stderr, "bof3: no PS1 call dispatcher on this platform\n");

    stup2();
    bof3::SeedKernelRam();
    SYS_Main();
    return 0;
}
