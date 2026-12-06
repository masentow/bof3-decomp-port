#include "platform/address_space.h"

#include <cstring>

#include "platform/os.h"

namespace bof3 {

bool MapAddressSpace() {
    constexpr std::uint32_t kPage = 0x1000u;  // the 1 KB scratchpad's page is mapped whole
    return os::MapFixed(kRamBase, kRamSize, "main RAM") &&
           os::MapFixed(kScratchpadBase & ~(kPage - 1), kPage, "the scratchpad");
}

void SeedKernelRam() {
    constexpr std::uint32_t kTcbTablePointer = 0x80000110u;
    constexpr std::uint32_t kTcbTable = 0x8000E000u;  // inside the 64 KB BIOS area the game never uses
    std::memcpy(HostPointer(kTcbTablePointer), &kTcbTable, sizeof(kTcbTable));
}

}  // namespace bof3
