#include "platform/dispatch.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "platform/address_space.h"

#if !defined(_WIN32)
#include <ucontext.h>
#endif

namespace bof3 {

namespace {

std::uint32_t Fnv1a(const std::uint8_t* p, std::uint32_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint32_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

}  // namespace

const DispatchEntry* FindEntry(std::uint32_t address) {
    const DispatchEntry* begin = kDispatchEntries;
    const DispatchEntry* end = kDispatchEntries + kDispatchEntryCount;
    auto it = std::lower_bound(begin, end, address,
                               [](const DispatchEntry& e, std::uint32_t a) { return e.address < a; });
    if (it == end || it->address != address) return nullptr;
    if (it + 1 == end || (it + 1)->address != address) return it;  // one image owns the address
    for (; it != end && it->address == address; ++it) {
        if (!InRam(address + it->size - 1)) continue;
        if (Fnv1a(RamPointer(address), it->size) == it->hash) return it;
    }
    return nullptr;
}

#if !defined(_WIN32)

namespace {

struct sigaction g_previous;

// gregs index of each x86 register number (ModRM/SIB encoding order).
constexpr int kRegByNumber[8] = {REG_EAX, REG_ECX, REG_EDX, REG_EBX, REG_ESP, REG_EBP, REG_ESI, REG_EDI};

// The register an instruction uses as the base of its memory operand, or -1 when the
// operand has none (an absolute address) or the encoding is not one this reads. Enough
// x86 for the loads and stores a compiler emits: prefixes, one- and two-byte opcodes,
// ModRM and SIB.
int BaseRegister(const std::uint8_t* ip) {
    for (int n = 0; n < 4; ++n, ++ip) {  // operand size, repeat, segment and lock prefixes
        std::uint8_t b = *ip;
        if (b != 0x66 && b != 0x67 && b != 0xF0 && b != 0xF2 && b != 0xF3 && b != 0x2E && b != 0x36 &&
            b != 0x3E && b != 0x26 && b != 0x64 && b != 0x65)
            break;
    }
    std::uint8_t op = *ip++;
    if (op >= 0xA0 && op <= 0xA3) return -1;           // mov with an absolute offset
    if (op == 0xA4 || op == 0xA5 || op == 0xAC || op == 0xAD) return 6;  // movs, lods: esi
    if (op == 0xAA || op == 0xAB || op == 0xAE || op == 0xAF || op == 0xA6 || op == 0xA7) return 7;  // stos, scas, cmps: edi
    if (op == 0x0F) {
        std::uint8_t op2 = *ip++;
        if (op2 == 0x38 || op2 == 0x3A) ++ip;
    }
    std::uint8_t modrm = *ip++;
    int mod = modrm >> 6, rm = modrm & 7;
    if (mod == 3) return -1;
    if (rm == 4) {
        std::uint8_t sib = *ip;
        int base = sib & 7;
        if (base == 5 && mod == 0) return -1;
        return base;
    }
    if (rm == 5 && mod == 0) return -1;
    return rm;
}

// The PS1 mirrors its 2 MB of RAM at 0x00000000 (KUSEG) and 0x80000000 (KSEG0). The host
// cannot map the low copy, so a game access through a low pointer (retail reads
// through null pointers that point at kernel RAM on the console) faults; moving the
// base register to the KSEG0 copy and retrying gives the console's result.
bool RebaseLowAccess(ucontext_t* uc, std::uint32_t address) {
    if (address >= kRamSize) return false;
    auto* ip = reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(uc->uc_mcontext.gregs[REG_EIP]));
    int reg = BaseRegister(ip);
    if (reg < 0 || reg == 4) return false;
    auto& value = uc->uc_mcontext.gregs[kRegByNumber[reg]];
    auto base = static_cast<std::uint32_t>(value);
    if (base >= kRamSize) return false;
    value = static_cast<greg_t>(base | kRamBase);

    static std::uint32_t logged[64];
    static unsigned logged_count;
    auto eip = static_cast<std::uint32_t>(uc->uc_mcontext.gregs[REG_EIP]);
    for (unsigned i = 0; i < logged_count; ++i)
        if (logged[i] == eip) return true;
    if (logged_count < 64) {
        logged[logged_count++] = eip;
        std::fprintf(stderr, "bof3: low-RAM access 0x%08X at host 0x%08X, rebased to KSEG0\n", address, eip);
    }
    return true;
}

[[noreturn]] void Fatal(const char* what, std::uint32_t address, const DispatchEntry* entry) {
    // Diagnostics on the way down; the process is already lost.
    std::fprintf(stderr, "bof3: %s 0x%08X%s%s\n", what, address, entry ? " " : "", entry ? entry->name : "");
    std::signal(SIGSEGV, SIG_DFL);
    std::abort();
}

void OnFault(int sig, siginfo_t* info, void* context) {
    auto* uc = static_cast<ucontext_t*>(context);
    auto pc = static_cast<std::uint32_t>(uc->uc_mcontext.gregs[REG_EIP]);
    if (InRam(pc)) {
        const DispatchEntry* entry = FindEntry(pc);
        if (!entry) Fatal("call to a PS1 address with no known function:", pc, nullptr);
        auto native = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(entry->native));
        if (native == entry->address) Fatal("call to a function with no native body:", pc, entry);
        // cdecl: arguments and the return address are already on the stack.
        uc->uc_mcontext.gregs[REG_EIP] = static_cast<greg_t>(native);
        return;
    }
    if (RebaseLowAccess(uc, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info->si_addr)))) return;
    // Not ours: hand it back to whoever was there before (PsyZ, SDL or the default).
    if (g_previous.sa_flags & SA_SIGINFO) {
        if (g_previous.sa_sigaction) return g_previous.sa_sigaction(sig, info, context);
    } else if (g_previous.sa_handler != SIG_DFL && g_previous.sa_handler != SIG_IGN && g_previous.sa_handler) {
        return g_previous.sa_handler(sig);
    }
    Fatal("memory fault at", static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info->si_addr)), nullptr);
}

}  // namespace

bool InstallDispatcher() {
    static char alt_stack[64 * 1024];
    stack_t ss{};
    ss.ss_sp = alt_stack;
    ss.ss_size = sizeof(alt_stack);
    sigaltstack(&ss, nullptr);

    struct sigaction sa {};
    sa.sa_sigaction = OnFault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    return sigaction(SIGSEGV, &sa, &g_previous) == 0;
}

#else

bool InstallDispatcher() {
    // Windows: a vectored exception handler doing the same on EXCEPTION_ACCESS_VIOLATION
    // (DEP execute fault) is backlog.
    return false;
}

#endif

}  // namespace bof3
