// PS-X EXE images: the main executable and the logo player.
#pragma once

#include <cstdint>
#include <span>

namespace bof3 {

struct PsxExe {
    std::uint32_t pc0;     // entry point
    std::uint32_t gp0;
    std::uint32_t t_addr;  // load address of the text (code and data) block
    std::uint32_t t_size;
    std::uint32_t b_addr;  // BSS, zero-filled
    std::uint32_t b_size;
};

// Checks the "PS-X EXE" header and copies the text block to its PS1 address, which
// must be mapped. Returns the header on success.
bool LoadPsxExe(std::span<const std::uint8_t> file, PsxExe& out);

}  // namespace bof3
