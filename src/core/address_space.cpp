// The BIOS state the game expects in kernel RAM before its own code runs.
#include "core/address_space.h"

#include <cstdint>
#include <cstring>

namespace bof3 {

namespace {

constexpr std::uint32_t kTcbTablePointer = 0x80000110U;
constexpr std::uint32_t kTcbTable = 0x8000E000U;  // in the 64 KB BIOS area the game never uses

}  // namespace

void SeedKernelRam() {
    std::memcpy(HostPointer(kTcbTablePointer), &kTcbTable, sizeof(kTcbTable));
}

}  // namespace bof3
