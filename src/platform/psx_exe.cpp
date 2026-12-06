#include "platform/psx_exe.h"

#include <cstdio>
#include <cstring>

#include "platform/address_space.h"

namespace bof3 {

namespace {

constexpr std::size_t kHeaderSize = 0x800;

std::uint32_t Le32(const std::uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

}  // namespace

bool LoadPsxExe(std::span<const std::uint8_t> file, PsxExe& out) {
    if (file.size() < kHeaderSize || std::memcmp(file.data(), "PS-X EXE", 8) != 0) {
        std::fprintf(stderr, "bof3: not a PS-X EXE file\n");
        return false;
    }
    const std::uint8_t* h = file.data();
    out = {Le32(h + 0x10), Le32(h + 0x14), Le32(h + 0x18), Le32(h + 0x1C), Le32(h + 0x28), Le32(h + 0x2C)};
    if (file.size() < kHeaderSize + out.t_size || !InRam(out.t_addr) || !InRam(out.t_addr + out.t_size - 1)) {
        std::fprintf(stderr, "bof3: PS-X EXE text block does not fit RAM\n");
        return false;
    }
    std::memcpy(HostPointer(out.t_addr), h + kHeaderSize, out.t_size);
    if (out.b_size != 0 && InRam(out.b_addr)) std::memset(HostPointer(out.b_addr), 0, out.b_size);
    return true;
}

}  // namespace bof3
