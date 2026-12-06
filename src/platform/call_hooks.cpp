#include "platform/call_hooks.h"

#include <array>
#include <cstring>

#include "platform/address_space.h"

namespace bof3 {

namespace {

constexpr std::uint8_t kJmpRel32 = 0xE9;

std::array<std::uint8_t, kThunkSize> Thunk(std::uint32_t address, const void* native) {
    const auto target = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(native));
    const std::uint32_t rel = target - (address + kThunkSize);
    std::array<std::uint8_t, kThunkSize> thunk{kJmpRel32};
    std::memcpy(&thunk[1], &rel, sizeof(rel));
    return thunk;
}

}  // namespace

void WriteHook(std::uint32_t address, std::uint32_t size, const void* native) {
    std::uint8_t* code = HostPointer(address);
    std::memset(code, kTrapOpcode, size);
    if (native && size >= kThunkSize) std::memcpy(code, Thunk(address, native).data(), kThunkSize);
}

bool HookIntact(std::uint32_t address, std::uint32_t size, const void* native) {
    const std::uint8_t* code = HostPointer(address);
    if (native && size >= kThunkSize) return std::memcmp(code, Thunk(address, native).data(), kThunkSize) == 0;
    return size == 0 || code[0] == kTrapOpcode;
}

}  // namespace bof3
