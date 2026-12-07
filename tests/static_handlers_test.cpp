// An overlay whose retail handler table points at file-local (static) functions: the thunks
// reach them through the table, though no other unit can name them.
#include "core/address_space.h"
#include "core/overlay_registry.h"
#include "os/memory.h"

#include "check.h"
#include "images.h"

#include <array>
#include <cstdint>
#include <cstring>

namespace bof3::test {

namespace {

constexpr std::uint32_t kHandlerWindow = kWindow + 0x10000U;
constexpr std::uint32_t kHandlerTable = kHandlerWindow + 0x8000U;
constexpr std::uint32_t kHandlerCount = 3;
constexpr std::uint8_t kSeed = 0x33;

// The overlay's handlers, as `static` in its unit.
int Idle() {
    return 10;
}

int Walk() {
    return 11;
}

int Talk() {
    return 12;
}

// Calls handler `state` the way the game does: through the table in retail data.
int Dispatch(std::uint32_t state) {
    std::uint32_t handler = 0;
    std::memcpy(&handler, HostPointer(kHandlerTable + (state * sizeof(handler))), sizeof(handler));
    return CallAt(handler);
}

}  // namespace

void TestStaticHandlers() {
    const auto code = RetailCode(kSeed, kHandlerCount);
    const std::array functions = {
        ImageFunction{kHandlerWindow, kFunctionSize, HashOf(code, 0), "Idle",
                      reinterpret_cast<const void*>(&Idle)},
        ImageFunction{kHandlerWindow + kFunctionSize, kFunctionSize, HashOf(code, 1), "Walk",
                      reinterpret_cast<const void*>(&Walk)},
        ImageFunction{kHandlerWindow + (2 * kFunctionSize), kFunctionSize, HashOf(code, 2), "Talk",
                      reinterpret_cast<const void*>(&Talk)},
    };
    const std::array images = {ProgramImage{"handlers", functions}};
    OverlayRegistry registry(images, os::SetExecutable);

    std::memcpy(HostPointer(kHandlerWindow), code.data(), code.size());
    std::array<std::uint32_t, kHandlerCount> table{};
    for (std::uint32_t i = 0; i < kHandlerCount; ++i) {
        table[i] = kHandlerWindow + (i * kFunctionSize);
    }
    std::memcpy(HostPointer(kHandlerTable), table.data(), sizeof(table));

    CHECK(registry.Refresh() == 1);
    CHECK(Dispatch(0) == 10 && Dispatch(1) == 11 && Dispatch(2) == 12);
}

}  // namespace bof3::test
