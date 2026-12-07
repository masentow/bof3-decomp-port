// The fault and trap diagnostics: an unserved call named with its caller, a call into a
// window loaded since the last refresh installed and resumed, low-pointer reads rebased.
#include "dev/call_redirect.h"

#include "core/address_space.h"
#include "core/overlay_registry.h"
#include "dev/fault.h"

#include "x86_operand.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>

namespace bof3 {

namespace {

constexpr int kUnservedExitStatus = 3;
constexpr std::size_t kMaxLoggedLowReads = 64;
constexpr std::size_t kMessageSize = 256;

// The diagnostics' state: one per process, as the fault handler is.
struct Redirect {
    OverlayRegistry* registry = nullptr;
    void (*on_exit)() = nullptr;
    std::size_t fallback_hits = 0;
    std::array<std::uint32_t, kMaxLoggedLowReads> logged_low_reads{};
    std::size_t logged_low_read_count = 0;
};

Redirect g_redirect;

using Message = std::array<char, kMessageSize>;

[[noreturn]] void Unserved(const Message& what, std::uint32_t address, std::uint32_t caller) {
    std::fprintf(stderr, "bof3: %s (at 0x%08X, called from host 0x%08X)\n", what.data(), address,
                 caller);
    if (g_redirect.on_exit) {
        g_redirect.on_exit();
    }
    std::fflush(nullptr);
    std::_Exit(kUnservedExitStatus);
}

// The return address a call left on the stack.
std::uint32_t Caller(const dev::FaultRegisters& regs) {
    const std::uint32_t esp = *regs.gpr[dev::kEsp];
    return *reinterpret_cast<const std::uint32_t*>(static_cast<std::uintptr_t>(esp));
}

// One line per instruction that read through a low pointer, the first time it does.
void LogLowRead(std::uint32_t address, std::uint32_t pc) {
    const auto logged =
        std::span(g_redirect.logged_low_reads).first(g_redirect.logged_low_read_count);
    if (std::ranges::find(logged, pc) != logged.end() ||
        g_redirect.logged_low_read_count == kMaxLoggedLowReads) {
        return;
    }

    g_redirect.logged_low_reads[g_redirect.logged_low_read_count++] = pc;
    std::fprintf(stderr, "bof3: low-RAM access 0x%08X at host 0x%08X, rebased to KSEG0\n", address,
                 pc);
}

// The PS1 mirrors its RAM at 0x00000000 (KUSEG) and 0x80000000 (KSEG0); the host cannot
// map the low copy (retail reads through null pointers that point at kernel RAM on the
// console). Moving the base register to the KSEG0 copy and retrying gives the console's
// result.
bool RebaseLowAccess(dev::FaultRegisters& regs, std::uint32_t address) {
    if (address >= kRamSize || *regs.pc < kRamSize) {
        return false;
    }

    const int reg = dev::BaseRegister(HostPointer(*regs.pc));
    if (reg == dev::kNoBaseRegister || reg == dev::kEsp || *regs.gpr[reg] >= kRamSize) {
        return false;
    }

    *regs.gpr[reg] |= kRamBase;
    LogLowRead(address, *regs.pc);
    return true;
}

Message DescribeUnservedCall(const ImageFunction* function) {
    Message what{};
    if (!function) {
        std::snprintf(what.data(), what.size(),
                      "the game called code no program image has at that address");
    } else if (!function->HasBody()) {
        std::snprintf(what.data(), what.size(),
                      "the game called %s, which has no native body yet (its unit does not build)",
                      function->name);
    } else {
        std::snprintf(what.data(), what.size(),
                      "the game called %s, but its image is not complete in RAM", function->name);
    }
    return what;
}

bool OnCallIntoRam(dev::FaultRegisters& regs, std::uint32_t pc) {
    OverlayRegistry& registry = *g_redirect.registry;
    registry.Refresh();

    const ImageFunction* function = registry.FunctionAt(pc);
    if (function && registry.InstalledFunctionCovering(pc, nullptr) == function) {
        ++g_redirect.fallback_hits;
        return true;  // resume at pc: the thunk is there now
    }
    Unserved(DescribeUnservedCall(function), pc, Caller(regs));
}

bool OnTrap(dev::FaultRegisters& regs, std::uint32_t address) {
    const ProgramImage* image = nullptr;
    const ImageFunction* function = g_redirect.registry->InstalledFunctionCovering(address, &image);
    if (!function) {
        return false;  // not one of ours
    }

    Message what{};
    if (address == function->address) {
        std::snprintf(what.data(), what.size(),
                      "the game called %s (%s), which has no native body yet", function->name,
                      image->name);
    } else {
        std::snprintf(what.data(), what.size(), "the game jumped into the middle of %s+0x%X (%s)",
                      function->name, address - function->address, image->name);
    }
    Unserved(what, address, Caller(regs));
}

bool OnFault(dev::FaultKind kind, dev::FaultRegisters& regs, std::uint32_t address) {
    if (kind == dev::FaultKind::kTrap) {
        return OnTrap(regs, address);
    }

    const std::uint32_t pc = *regs.pc;
    if (InRam(pc)) {
        return OnCallIntoRam(regs, pc);
    }
    if (RebaseLowAccess(regs, address)) {
        return true;
    }

    std::fprintf(stderr, "bof3: memory fault at 0x%08X (host pc 0x%08X)\n", address, pc);
    return false;
}

}  // namespace

bool InstallCallRedirect(OverlayRegistry& registry, void (*on_exit)()) {
    g_redirect.registry = &registry;
    g_redirect.on_exit = on_exit;
    return dev::InstallFaultHandler(OnFault);
}

std::size_t FallbackHits() {
    return g_redirect.fallback_hits;
}

}  // namespace bof3
