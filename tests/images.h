// Synthetic program images for the registry tests: retail-looking bytes, their hashes, and
// calls through PS1 addresses run in a child process when they may end it.
#pragma once

#include <cstdint>
#include <vector>

namespace bof3::test {

inline constexpr std::uint32_t kWindow = 0x80100000U;  // one load window two images share
inline constexpr std::uint32_t kFunctionSize = 16;
inline constexpr int kUnservedExitStatus = 3;

// `count` functions of distinct bytes starting from `seed`.
std::vector<std::uint8_t> RetailCode(std::uint8_t seed, std::uint32_t count);

// FNV-1a of function `index` of `code`, as the build hashes retail bytes.
std::uint32_t HashOf(const std::vector<std::uint8_t>& code, std::uint32_t index);

// The `native` field of a function whose unit did not build.
const void* NoBody(std::uint32_t address);

// Copies `code` into the load window, as the game's loader would.
void Load(const std::vector<std::uint8_t>& code);

int CallAt(std::uint32_t address);

// The exit status of a child process that calls `address`, its stderr silenced.
int ExitStatusOfCall(std::uint32_t address);

}  // namespace bof3::test
