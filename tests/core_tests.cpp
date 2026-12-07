// The port core on synthetic inputs, no game data: the address space, program images
// (install, window reuse, the trap, a wrong image), the disc sources and PS-X EXE loading.
#include "core/address_space.h"
#include "core/call_hooks.h"
#include "core/disc_source.h"
#include "core/overlay_registry.h"
#include "core/psx_exe.h"
#include "dev/call_redirect.h"
#include "os/memory.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

int g_failures;

void Check(bool ok, const char* what, int line) {
    if (ok) {
        return;
    }
    std::fprintf(stderr, "core_tests.cpp:%d: FAILED: %s\n", line, what);
    ++g_failures;
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace bof3;

std::uint32_t Fnv1a(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint8_t b : bytes) {
        h = (h ^ b) * 0x01000193u;
    }
    return h;
}

// Two images that share one load window, as two overlays do: each has two functions.
constexpr std::uint32_t kWindow = 0x80100000u;
constexpr std::uint32_t kFunctionSize = 16;
constexpr std::uint32_t kTable = 0x80120000u;  // a retail table of code addresses

extern "C" int FirstA() {
    return 1;
}

extern "C" int SecondA() {
    return 2;
}

extern "C" int FirstB() {
    return 3;
}

std::vector<std::uint8_t> RetailCode(std::uint8_t seed) {
    std::vector<std::uint8_t> code(2 * kFunctionSize);
    for (std::size_t i = 0; i < code.size(); ++i) {
        code[i] = static_cast<std::uint8_t>(seed + i * 7);
    }
    return code;
}

std::uint32_t HashOf(const std::vector<std::uint8_t>& code, std::uint32_t index) {
    return Fnv1a(
        {code.begin() + index * kFunctionSize, code.begin() + (index + 1) * kFunctionSize});
}

const void* NoBody(std::uint32_t address) {
    return reinterpret_cast<const void*>(address);
}

void Load(const std::vector<std::uint8_t>& code) {
    std::memcpy(HostPointer(kWindow), code.data(), code.size());
}

int CallAt(std::uint32_t address) {
    return reinterpret_cast<int (*)()>(static_cast<std::uintptr_t>(address))();
}

// The exit status of a child process that calls `address` (a call the port cannot serve ends
// the process, so it runs in a child with its message silenced).
int ExitStatusOfCall(std::uint32_t address) {
    const pid_t child = fork();
    if (child == 0) {
        const int null = open("/dev/null", O_WRONLY);
        dup2(null, STDERR_FILENO);
        CallAt(address);
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void TestProgramImages() {
    const auto code_a = RetailCode(0x10);
    const auto code_b = RetailCode(0x80);
    const ImageFunction functions_a[] = {
        {kWindow, kFunctionSize, HashOf(code_a, 0), "FirstA",
         reinterpret_cast<const void*>(&FirstA)},
        {kWindow + kFunctionSize, kFunctionSize, HashOf(code_a, 1), "SecondA",
         reinterpret_cast<const void*>(&SecondA)},
    };
    const ImageFunction functions_b[] = {
        {kWindow, kFunctionSize, HashOf(code_b, 0), "FirstB",
         reinterpret_cast<const void*>(&FirstB)},
        {kWindow + kFunctionSize, kFunctionSize, HashOf(code_b, 1), "SecondB",
         NoBody(kWindow + kFunctionSize)},
    };
    const ProgramImage images[] = {{"a", functions_a}, {"b", functions_b}};
    OverlayRegistry registry(images, os::SetExecutable);
    CHECK(InstallCallRedirect(registry, nullptr));

    // Nothing loaded: nothing installed.
    CHECK(registry.Refresh() == 0);

    // Image A lands: calls through its retail addresses reach the native bodies.
    Load(code_a);
    CHECK(registry.Refresh() == 1);
    CHECK(registry.IsInstalled(images[0]));
    CHECK(CallAt(kWindow) == 1);
    const std::uint32_t table[] = {kWindow + kFunctionSize};
    std::memcpy(HostPointer(kTable), table, sizeof(table));
    std::uint32_t pointer = 0;
    std::memcpy(&pointer, HostPointer(kTable), sizeof(pointer));
    CHECK(CallAt(pointer) == 2);
    CHECK(HostPointer(kWindow)[kThunkSize] == kTrapOpcode);

    // Image B replaces it in the same window.
    Load(code_b);
    CHECK(registry.Refresh() == 1);
    CHECK(!registry.IsInstalled(images[0]));
    CHECK(registry.IsInstalled(images[1]));
    CHECK(CallAt(kWindow) == 3);
    CHECK(registry.MissingBodies().size() == 1);

    // A jump into the middle of a function, and a call to one with no native body, stop
    // with status 3.
    CHECK(ExitStatusOfCall(kWindow + 8) == 3);
    CHECK(ExitStatusOfCall(kWindow + kFunctionSize) == 3);

    // Bytes that are neither image: nothing is installed, and a call stops with status 3.
    auto wrong = code_a;
    wrong.back() ^= 0xFF;
    Load(wrong);
    CHECK(registry.Refresh() == 0);
    CHECK(!registry.IsInstalled(images[0]) && !registry.IsInstalled(images[1]));
    CHECK(ExitStatusOfCall(kWindow) == 3);
}

void TestPsxExe() {
    std::vector<std::uint8_t> file(0x800 + 0x10, 0);
    std::memcpy(file.data(), "PS-X EXE", 8);
    const std::uint32_t header[] = {0x80010000u /*pc0*/, 0, 0x80010000u /*t_addr*/,
                                    0x10 /*t_size*/};
    std::memcpy(file.data() + 0x10, header, sizeof(header));
    std::memset(file.data() + 0x800, 0xAB, 0x10);
    PsxExe exe{};
    CHECK(LoadPsxExe(file, exe));
    CHECK(exe.t_addr == 0x80010000u && HostPointer(0x8001000Fu)[0] == 0xAB);
    file[0] = 'X';
    CHECK(!LoadPsxExe(file, exe));
}

void TestExtractedTree() {
    namespace fs = std::filesystem;
    const fs::path root =
        fs::temp_directory_path() / ("bof3-core-tests-" + std::to_string(getpid()));
    fs::create_directories(root / "BIN");
    const std::string cnf = "BOOT = cdrom:\\SLUS_004.22;1\n";
    std::vector<std::uint8_t> data(kSectorSize + 100);
    for (std::size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<std::uint8_t>(i);
    }
    std::vector<std::uint8_t> xa(2 * kXaSectorSize, 0x5A);
    std::ofstream(root / "SYSTEM.CNF", std::ios::binary) << cnf;
    std::ofstream(root / "SLUS_004.22", std::ios::binary)
        .write(reinterpret_cast<const char*>(data.data()), data.size());
    std::ofstream(root / "BIN/A.STR", std::ios::binary)
        .write(reinterpret_cast<const char*>(xa.data()), xa.size());

    const LayoutFile layout[] = {
        {"SYSTEM.CNF", 20, static_cast<std::uint32_t>(cnf.size())},
        {"SLUS_004.22", 21, static_cast<std::uint32_t>(data.size())},
        {"BIN/A.STR", 30, static_cast<std::uint32_t>(xa.size())},
    };
    const fs::path candidates[] = {root / "missing", root};
    const auto disc = LocateDisc(candidates, layout);
    CHECK(disc != nullptr);
    if (!disc) {
        return;
    }

    const auto exe = disc->Find("\\SLUS_004.22;1");
    CHECK(exe && exe->lba == 21 && exe->size == data.size());
    CHECK(disc->ReadFile("SLUS_004.22") == data);
    const auto stream = disc->Find("BIN/A.STR");
    CHECK(stream && stream->size == 2 * kSectorSize);  // as the drive reports a Form 2 file

    std::uint8_t raw[kRawSectorSize];
    CHECK(disc->ReadSector(31, raw));
    CHECK(raw[15] == 2 && raw[16] == 0x5A && raw[16 + kXaSectorSize - 1] == 0x5A);
    CHECK(raw[12] == 0x00 && raw[13] == 0x02 && raw[14] == 0x31);  // BCD 00:02:31 = LBA 31 + 150
    CHECK(!disc->ReadSector(25, raw));

    const std::vector<std::uint8_t> cnf_bytes(cnf.begin(), cnf.end());
    const IdentityFile right[] = {{"SYSTEM.CNF", static_cast<std::uint32_t>(cnf.size()), nullptr}};
    const std::string sha = Sha1Hex(cnf_bytes);
    const IdentityFile files[] = {{"SYSTEM.CNF", right[0].size, sha.c_str()}};
    CHECK(!CheckIdentity(*disc, {"SLUS-00422", "NTSC-U", files}));
    const IdentityFile wrong[] = {
        {"SYSTEM.CNF", right[0].size, "0000000000000000000000000000000000000000"}};
    CHECK(CheckIdentity(*disc, {"SLUS-00422", "NTSC-U", wrong}).has_value());
    CHECK(Sha1Hex({}) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");

    fs::remove_all(root);
}

}  // namespace

int main() {
    if (!os::MapFixed(kRamBase, kRamSize, "main RAM")) {
        return 1;
    }
    TestPsxExe();
    TestProgramImages();
    TestExtractedTree();
    if (g_failures == 0) {
        std::printf("core tests: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
