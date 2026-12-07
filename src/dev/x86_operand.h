// Enough x86 decoding to find the base register of the memory operand that faulted.
#pragma once

#include <cstdint>

namespace bof3::dev {

inline constexpr int kNoBaseRegister = -1;
inline constexpr int kEsp = 4;

// The register number (ModRM order: eax, ecx, edx, ebx, esp, ebp, esi, edi) an instruction
// uses as the base of its memory operand, or kNoBaseRegister when it has none (an absolute
// address) or the encoding is not one a compiler emits for loads and stores.
int BaseRegister(const std::uint8_t* instruction);

}  // namespace bof3::dev
