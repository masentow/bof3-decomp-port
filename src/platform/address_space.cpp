#include "platform/address_space.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace bof3 {

namespace {

bool MapFixed(std::uint32_t base, std::uint32_t size, const char* what) {
    void* want = reinterpret_cast<void*>(static_cast<std::uintptr_t>(base));
#if defined(_WIN32)
    void* got = VirtualAlloc(want, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (got != want) {
        std::fprintf(stderr, "bof3: cannot map %s at 0x%08X (error %lu); build with /LARGEADDRESSAWARE\n", what,
                     base, GetLastError());
        return false;
    }
#else
    // The scratchpad is 1 KB; the page that holds it is mapped whole.
    void* got = mmap(want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (got != want) {
        std::fprintf(stderr, "bof3: cannot map %s at 0x%08X: %s\n", what, base,
                     got == MAP_FAILED ? std::strerror(errno) : "the range is taken");
        if (got != MAP_FAILED) munmap(got, size);
        return false;
    }
#endif
    return true;
}

}  // namespace

bool MapAddressSpace() {
    constexpr std::uint32_t kPage = 0x1000u;
    return MapFixed(kRamBase, kRamSize, "main RAM") && MapFixed(kScratchpadBase & ~(kPage - 1), kPage, "the scratchpad");
}

void SeedKernelRam() {
    constexpr std::uint32_t kTcbTablePointer = 0x80000110u;
    constexpr std::uint32_t kTcbTable = 0x8000E000u;  // inside the 64 KB BIOS area the game never uses
    std::memcpy(RamPointer(kTcbTablePointer), &kTcbTable, sizeof(kTcbTable));
}

}  // namespace bof3
