#include "platform/call_redirect.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "platform/address_space.h"
#include "platform/os.h"

namespace bof3 {

namespace {

std::span<const DispatchEntry> g_table;
void (*g_on_exit)();

bool HasNativeBody(const DispatchEntry& e) {
    return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(e.native)) != e.address;
}

std::uint32_t Fnv1a(const std::uint8_t* p, std::uint32_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint32_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

// The register number (ModRM order) an instruction uses as the base of its memory operand,
// or -1 when it has none (an absolute address) or the encoding is not one this reads.
// Enough x86 for the loads and stores a compiler emits: prefixes, one- and two-byte
// opcodes, ModRM and SIB.
int BaseRegister(const std::uint8_t* ip) {
    for (int n = 0; n < 4; ++n, ++ip) {  // operand size, repeat, segment and lock prefixes
        std::uint8_t b = *ip;
        if (b != 0x66 && b != 0x67 && b != 0xF0 && b != 0xF2 && b != 0xF3 && b != 0x2E && b != 0x36 &&
            b != 0x3E && b != 0x26 && b != 0x64 && b != 0x65)
            break;
    }
    std::uint8_t op = *ip++;
    if (op >= 0xA0 && op <= 0xA3) return -1;                              // mov with an absolute offset
    if (op == 0xA4 || op == 0xA5 || op == 0xAC || op == 0xAD) return 6;  // movs, lods: esi
    if (op == 0xAA || op == 0xAB || op == 0xAE || op == 0xAF || op == 0xA6 || op == 0xA7) return 7;  // edi
    if (op == 0x0F) {
        std::uint8_t op2 = *ip++;
        if (op2 == 0x38 || op2 == 0x3A) ++ip;
    }
    std::uint8_t modrm = *ip++;
    int mod = modrm >> 6, rm = modrm & 7;
    if (mod == 3) return -1;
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
bool RebaseLowAccess(os::FaultRegisters& regs, std::uint32_t address) {
    if (address >= kRamSize) return false;
    int reg = BaseRegister(HostPointer(*regs.pc));
    if (reg < 0 || reg == 4) return false;
    std::uint32_t& base = *regs.gpr[reg];
    if (base >= kRamSize) return false;
    base |= kRamBase;

    static std::uint32_t logged[64];
    static unsigned logged_count;
    for (unsigned i = 0; i < logged_count; ++i)
        if (logged[i] == *regs.pc) return true;
    if (logged_count < 64) {
        logged[logged_count++] = *regs.pc;
        std::fprintf(stderr, "bof3: low-RAM access 0x%08X at host 0x%08X, rebased to KSEG0\n", address, *regs.pc);
    }
    return true;
}

bool OnFault(os::FaultRegisters& regs, std::uint32_t address) {
    std::uint32_t pc = *regs.pc;
    if (InRam(pc)) {
        const DispatchEntry* entry = FindEntry(pc);
        if (!entry || !HasNativeBody(*entry)) {
            std::uint32_t caller = *reinterpret_cast<const std::uint32_t*>(static_cast<std::uintptr_t>(*regs.gpr[4]));
            std::fprintf(stderr, "bof3: the game called %s at 0x%08X (from host 0x%08X), which %s\n",
                         entry ? entry->name : "an unknown function", pc, caller,
                         entry ? "has no native body yet (its unit does not compile)" : "no image loaded there holds");
            if (g_on_exit) g_on_exit();
            std::fflush(nullptr);
            std::_Exit(3);
        }
        // cdecl: the arguments and the return address are already on the stack.
        *regs.pc = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(entry->native));
        return true;
    }
    if (RebaseLowAccess(regs, address)) return true;
    std::fprintf(stderr, "bof3: memory fault at 0x%08X (host pc 0x%08X)\n", address, pc);
    return false;
}

}  // namespace

void SetDispatchTable(std::span<const DispatchEntry> table) { g_table = table; }

const DispatchEntry* FindEntry(std::uint32_t address) {
    const auto [first, last] = std::ranges::equal_range(g_table, address, {}, &DispatchEntry::address);
    if (first == last) return nullptr;
    if (last - first == 1) return &*first;  // one image owns the address
    for (const DispatchEntry& e : std::ranges::subrange(first, last))
        if (InRam(address + e.size - 1) && Fnv1a(HostPointer(address), e.size) == e.hash) return &e;
    return nullptr;
}

bool InstallCallRedirect(void (*on_exit)()) {
    g_on_exit = on_exit;
    return os::InstallFaultHandler(OnFault);
}

std::vector<const DispatchEntry*> MissingBodies() {
    std::vector<const DispatchEntry*> missing;
    for (const DispatchEntry& e : g_table)
        if (!HasNativeBody(e)) missing.push_back(&e);
    return missing;
}

}  // namespace bof3
