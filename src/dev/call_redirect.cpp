#include "dev/call_redirect.h"

#include "core/address_space.h"
#include "core/overlay_registry.h"
#include "dev/fault.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace bof3 {

namespace {

OverlayRegistry* g_registry;
void (*g_on_exit)();
std::size_t g_fallback_hits;

[[noreturn]] void Unserved(const char* what, std::uint32_t address, std::uint32_t caller) {
    std::fprintf(stderr, "bof3: %s (at 0x%08X, called from host 0x%08X)\n", what, address, caller);
    if (g_on_exit) {
        g_on_exit();
    }
    std::fflush(nullptr);
    std::_Exit(3);
}

// The register number (ModRM order) an instruction uses as the base of its memory operand,
// or -1 when it has none (an absolute address) or the encoding is not one this reads.
// Enough x86 for the loads and stores a compiler emits: prefixes, one- and two-byte
// opcodes, ModRM and SIB.
int BaseRegister(const std::uint8_t* ip) {
    for (int n = 0; n < 4; ++n, ++ip) {  // operand size, repeat, segment and lock prefixes
        std::uint8_t b = *ip;
        if (b != 0x66 && b != 0x67 && b != 0xF0 && b != 0xF2 && b != 0xF3 && b != 0x2E &&
            b != 0x36 && b != 0x3E && b != 0x26 && b != 0x64 && b != 0x65) {
            break;
        }
    }
    std::uint8_t op = *ip++;
    if (op >= 0xA0 && op <= 0xA3) {
        return -1;  // mov with an absolute offset
    }
    if (op == 0xA4 || op == 0xA5 || op == 0xAC || op == 0xAD) {
        return 6;  // movs, lods: esi
    }
    if (op == 0xAA || op == 0xAB || op == 0xAE || op == 0xAF || op == 0xA6 || op == 0xA7) {
        return 7;  // edi
    }
    if (op == 0x0F) {
        std::uint8_t op2 = *ip++;
        if (op2 == 0x38 || op2 == 0x3A) {
            ++ip;
        }
    }
    std::uint8_t modrm = *ip++;
    int mod = modrm >> 6;
    int rm = modrm & 7;
    if (mod == 3) {
        return -1;
    }
    if (rm == 4) {
        int base = *ip & 7;
        return base == 5 && mod == 0 ? -1 : base;
    }
    return rm == 5 && mod == 0 ? -1 : rm;
}

// The PS1 mirrors its RAM at 0x00000000 (KUSEG) and 0x80000000 (KSEG0); the host cannot
// map the low copy (retail reads through null pointers that point at kernel RAM on the
// console). Moving the base register to the KSEG0 copy and retrying gives the console's
// result.
bool RebaseLowAccess(dev::FaultRegisters& regs, std::uint32_t address) {
    if (address >= kRamSize) {
        return false;
    }
    int reg = BaseRegister(HostPointer(*regs.pc));
    if (reg < 0 || reg == 4) {
        return false;
    }
    std::uint32_t& base = *regs.gpr[reg];
    if (base >= kRamSize) {
        return false;
    }
    base |= kRamBase;

    static std::uint32_t logged[64];
    static unsigned logged_count;
    for (unsigned i = 0; i < logged_count; ++i) {
        if (logged[i] == *regs.pc) {
            return true;
        }
    }
    if (logged_count < 64) {
        logged[logged_count++] = *regs.pc;
        std::fprintf(stderr, "bof3: low-RAM access 0x%08X at host 0x%08X, rebased to KSEG0\n",
                     address, *regs.pc);
    }
    return true;
}

// The return address a call left on the stack.
std::uint32_t Caller(const dev::FaultRegisters& regs) {
    return *reinterpret_cast<const std::uint32_t*>(static_cast<std::uintptr_t>(*regs.gpr[4]));
}

bool OnCallIntoRam(dev::FaultRegisters& regs, std::uint32_t pc) {
    g_registry->Refresh();
    const ImageFunction* f = g_registry->FunctionAt(pc);
    const ProgramImage* image = nullptr;
    if (f && g_registry->InstalledFunctionCovering(pc, &image) == f) {
        ++g_fallback_hits;
        return true;  // resume at pc: the hook is there now
    }
    char what[256];
    if (!f) {
        std::snprintf(what, sizeof(what),
                      "the game called code no program image has at that address");
    } else if (!f->HasBody()) {
        std::snprintf(what, sizeof(what),
                      "the game called %s, which has no native body yet (its unit does not build)",
                      f->name);
    } else {
        std::snprintf(what, sizeof(what),
                      "the game called %s, but its image is not complete in RAM", f->name);
    }
    Unserved(what, pc, Caller(regs));
}

bool OnTrap(dev::FaultRegisters& regs, std::uint32_t address) {
    const ProgramImage* image = nullptr;
    const ImageFunction* f = g_registry->InstalledFunctionCovering(address, &image);
    if (!f) {
        return false;  // not one of ours
    }
    char what[256];
    if (address == f->address) {
        std::snprintf(what, sizeof(what), "the game called %s (%s), which has no native body yet",
                      f->name, image->name);
    } else {
        std::snprintf(what, sizeof(what), "the game jumped into the middle of %s+0x%X (%s)",
                      f->name, address - f->address, image->name);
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
    g_registry = &registry;
    g_on_exit = on_exit;
    return dev::InstallFaultHandler(OnFault);
}

std::size_t FallbackHits() {
    return g_fallback_hits;
}

}  // namespace bof3
