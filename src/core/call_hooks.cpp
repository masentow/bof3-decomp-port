// Entry thunks: a `jmp rel32` to the native body at a PS1 function entry, traps after it.
#include "core/call_hooks.h"

#include "core/address_space.h"

#include <array>
#include <cstdint>
#include <cstring>

namespace bof3 {

namespace {

constexpr std::uint8_t kJmpRel32 = 0xE9;

using Thunk = std::array<std::uint8_t, kThunkSize>;

Thunk MakeThunk(std::uint32_t address, const void* native) {
    const auto target = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(native));
    const std::uint32_t displacement = target - (address + kThunkSize);

    Thunk thunk{kJmpRel32};
    std::memcpy(&thunk[1], &displacement, sizeof(displacement));
    return thunk;
}

bool HasThunk(const void* native, std::uint32_t size) {
    return native != nullptr && size >= kThunkSize;
}

}  // namespace

namespace {

// The retail bytes each hook replaced, at their RAM offsets: the MIPS code a reference
// interpreter runs (dev/difftest).
std::array<std::uint8_t, kRamSize>& RetailShadow() {
    static std::array<std::uint8_t, kRamSize> shadow{};
    return shadow;
}

}  // namespace

void WriteHook(std::uint32_t address, std::uint32_t size, const void* native) {
    std::uint8_t* code = HostPointer(address);
    std::memcpy(RetailShadow().data() + (address - kRamBase), code, size);
    std::memset(code, kTrapOpcode, size);
    if (HasThunk(native, size)) {
        std::memcpy(code, MakeThunk(address, native).data(), kThunkSize);
    }
}

void CopyRetailCode(std::uint32_t address, std::uint32_t size, std::uint8_t* out) {
    std::memcpy(out, RetailShadow().data() + (address - kRamBase), size);
}

bool HookIntact(std::uint32_t address, std::uint32_t size, const void* native) {
    const std::uint8_t* code = HostPointer(address);
    if (HasThunk(native, size)) {
        return std::memcmp(code, MakeThunk(address, native).data(), kThunkSize) == 0;
    }
    return size == 0 || code[0] == kTrapOpcode;
}

}  // namespace bof3
