// The PS-X EXE loader on a minimal synthetic executable.
#include "core/address_space.h"
#include "core/psx_exe.h"

#include "check.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace bof3::test {

namespace {

constexpr std::size_t kHeaderSize = 0x800;
constexpr std::size_t kFieldsOffset = 0x10;
constexpr std::uint32_t kLoadAddress = 0x80010000U;
constexpr std::uint32_t kTextSize = 0x10;
constexpr std::uint8_t kFill = 0xAB;

}  // namespace

void TestPsxExe() {
    std::vector<std::uint8_t> file(kHeaderSize + kTextSize, 0);
    std::memcpy(file.data(), "PS-X EXE", 8);
    const std::array<std::uint32_t, 4> fields = {kLoadAddress, 0, kLoadAddress, kTextSize};
    std::memcpy(file.data() + kFieldsOffset, fields.data(), sizeof(fields));
    std::memset(file.data() + kHeaderSize, kFill, kTextSize);

    PsxExe exe{};
    CHECK(LoadPsxExe(file, exe));
    CHECK(exe.pc0 == kLoadAddress && exe.t_addr == kLoadAddress && exe.t_size == kTextSize);
    CHECK(HostPointer(kLoadAddress + kTextSize - 1)[0] == kFill);

    file[0] = 'X';
    CHECK(!LoadPsxExe(file, exe));
}

}  // namespace bof3::test
