// The memory operand's base register of an x86 load or store: prefixes, one- and two-byte
// opcodes, ModRM and SIB.
#include "x86_operand.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace bof3::dev {

namespace {

constexpr int kMaxPrefixes = 4;
constexpr std::array<std::uint8_t, 11> kPrefixes = {0x66, 0x67, 0xF0, 0xF2, 0xF3, 0x2E,
                                                    0x36, 0x3E, 0x26, 0x64, 0x65};
constexpr int kEsi = 6;
constexpr int kEdi = 7;
constexpr std::uint8_t kTwoByteEscape = 0x0F;
constexpr int kModRegister = 3;
constexpr int kRmSib = 4;
constexpr int kRmDisplacementOnly = 5;

bool IsPrefix(std::uint8_t byte) {
    return std::ranges::find(kPrefixes, byte) != kPrefixes.end();
}

// The base register an opcode implies with no ModRM byte, or nothing when it has a ModRM.
bool ImpliedBase(std::uint8_t opcode, int& base) {
    if (opcode >= 0xA0 && opcode <= 0xA3) {  // mov with an absolute offset
        base = kNoBaseRegister;
        return true;
    }
    if (opcode == 0xA4 || opcode == 0xA5 || opcode == 0xAC || opcode == 0xAD) {  // movs, lods
        base = kEsi;
        return true;
    }
    if ((opcode >= 0xA6 && opcode <= 0xA7) || (opcode >= 0xAA && opcode <= 0xAF)) {  // stos, scas
        base = kEdi;
        return true;
    }
    return false;
}

int ModRmBase(const std::uint8_t* modrm_byte) {
    const int mod = *modrm_byte >> 6;
    const int rm = *modrm_byte & 7;
    if (mod == kModRegister) {
        return kNoBaseRegister;
    }
    if (rm == kRmSib) {
        const int base = modrm_byte[1] & 7;
        return base == kRmDisplacementOnly && mod == 0 ? kNoBaseRegister : base;
    }
    return rm == kRmDisplacementOnly && mod == 0 ? kNoBaseRegister : rm;
}

}  // namespace

int BaseRegister(const std::uint8_t* instruction) {
    const std::uint8_t* ip = instruction;
    for (int n = 0; n < kMaxPrefixes && IsPrefix(*ip); ++n) {
        ++ip;
    }

    const std::uint8_t opcode = *ip++;
    int base = kNoBaseRegister;
    if (ImpliedBase(opcode, base)) {
        return base;
    }

    if (opcode == kTwoByteEscape) {
        const std::uint8_t second = *ip++;
        if (second == 0x38 || second == 0x3A) {  // three-byte opcodes
            ++ip;
        }
    }
    return ModRmBase(ip);
}

}  // namespace bof3::dev
