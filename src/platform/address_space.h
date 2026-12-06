// The PS1 memory the game addresses directly: main RAM and the scratchpad, mapped at their
// console addresses so retail data with absolute pointers loads unchanged. Port code turns
// a game address into a host pointer only through HostPointer.
#pragma once

#include <cstdint>

namespace bof3 {

inline constexpr std::uint32_t kRamBase = 0x80000000u;  // KSEG0
inline constexpr std::uint32_t kRamSize = 0x00200000u;  // 2 MB, mirrored at 0 (KUSEG)
inline constexpr std::uint32_t kScratchpadBase = 0x1F800000u;
inline constexpr std::uint32_t kScratchpadSize = 0x00000400u;

// Maps RAM and the scratchpad. False when an address range is taken; the reason is logged.
bool MapAddressSpace();

// The BIOS state the game reads from kernel RAM: the word at 0x80000110 points to the run
// of 0xC0-byte thread control blocks (SYS_ThreadInit takes blocks 1 to 4).
void SeedKernelRam();

inline bool InRam(std::uint32_t address) { return address - kRamBase < kRamSize; }

// The host location of a PS1 address in mapped memory (KSEG0 RAM or the scratchpad).
inline std::uint8_t* HostPointer(std::uint32_t address) {
    return reinterpret_cast<std::uint8_t*>(static_cast<std::uintptr_t>(address));
}

}  // namespace bof3
