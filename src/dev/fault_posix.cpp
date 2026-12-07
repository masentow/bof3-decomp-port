// POSIX x86: SIGSEGV and SIGTRAP with the ucontext registers.
#include "dev/fault.h"

#include <csignal>
#include <cstdint>

namespace bof3::dev {

namespace {

FaultHandler g_handler;
struct sigaction g_previous_segv;
struct sigaction g_previous_trap;

void OnSignal(int sig, siginfo_t* info, void* context) {
    auto* uc = static_cast<ucontext_t*>(context);
    auto* g = uc->uc_mcontext.gregs;
    static_assert(sizeof(greg_t) == sizeof(std::uint32_t), "a 32-bit host");
    FaultRegisters regs{{reinterpret_cast<std::uint32_t*>(&g[REG_EAX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_ECX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_EDX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_EBX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_ESP]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_EBP]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_ESI]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_EDI])},
                        reinterpret_cast<std::uint32_t*>(&g[REG_EIP])};
    const bool trap = sig == SIGTRAP;
    // After int3 the pc is past the opcode.
    const auto address =
        trap ? *regs.pc - 1
             : static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info->si_addr));
    if (g_handler && g_handler(trap ? FaultKind::kTrap : FaultKind::kAccess, regs, address)) {
        return;
    }
    const struct sigaction& previous = trap ? g_previous_trap : g_previous_segv;
    if (previous.sa_flags & SA_SIGINFO) {
        if (previous.sa_sigaction) {
            previous.sa_sigaction(sig, info, context);
            return;
        }
    } else if (previous.sa_handler != SIG_DFL && previous.sa_handler != SIG_IGN &&
               previous.sa_handler) {
        previous.sa_handler(sig);
        return;
    }
    std::signal(sig, SIG_DFL);  // re-raised on return: the default crash
}

}  // namespace

bool InstallFaultHandler(FaultHandler handler) {
    static char alt_stack[64 * 1024];
    stack_t ss{};
    ss.ss_sp = alt_stack;
    ss.ss_size = sizeof(alt_stack);
    sigaltstack(&ss, nullptr);
    g_handler = handler;
    struct sigaction sa{};
    sa.sa_sigaction = OnSignal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    return sigaction(SIGSEGV, &sa, &g_previous_segv) == 0 &&
           sigaction(SIGTRAP, &sa, &g_previous_trap) == 0;
}

}  // namespace bof3::dev
