// SHA-1 (FIPS 180-4), for the disc identity check only: two files hashed once at start-up.
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace bof3::disc {

inline constexpr std::size_t kSha1Size = 20;

// The SHA-1 digest of `data`.
std::array<std::uint8_t, kSha1Size> Sha1(std::span<const std::uint8_t> data);

}  // namespace bof3::disc
