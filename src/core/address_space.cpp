#include "core/address_space.h"

#include <cstring>

namespace bof3 {

void SeedKernelRam() {
    constexpr std::uint32_t kTcbTablePointer = 0x80000110u;
    constexpr std::uint32_t kTcbTable = 0x8000E000u;  // inside the 64 KB BIOS area the game never uses
    std::memcpy(HostPointer(kTcbTablePointer), &kTcbTable, sizeof(kTcbTable));
}

}  // namespace bof3
