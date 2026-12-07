// Disc paths as the game and the ISO 9660 directory spell them, compared one way.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace bof3::disc {

// "\BIN\BATTLE\battle.emi;1" -> "BIN/BATTLE/BATTLE.EMI": '/' separators, upper case, no
// leading separator, no ";1" version.
std::string NormalizePath(std::string_view path);

// The little-endian 32-bit word at `bytes`.
std::uint32_t ReadLe32(const std::uint8_t* bytes);

}  // namespace bof3::disc
