// Linux (and other POSIX x86 hosts): mmap, SIGSEGV with ucontext, ucontext fibers.
#include "platform/os.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>

#include <sys/mman.h>
#include <ucontext.h>

namespace bof3::os {

namespace {

FaultHandler g_handler;
struct sigaction g_previous_segv;
struct sigaction g_previous_trap;

void OnSignal(int sig, siginfo_t* info, void* context) {
    auto* uc = static_cast<ucontext_t*>(context);
    auto* g = uc->uc_mcontext.gregs;
    static_assert(sizeof(greg_t) == sizeof(std::uint32_t), "a 32-bit host");
    FaultRegisters regs{{reinterpret_cast<std::uint32_t*>(&g[REG_EAX]), reinterpret_cast<std::uint32_t*>(&g[REG_ECX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_EDX]), reinterpret_cast<std::uint32_t*>(&g[REG_EBX]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_ESP]), reinterpret_cast<std::uint32_t*>(&g[REG_EBP]),
                         reinterpret_cast<std::uint32_t*>(&g[REG_ESI]), reinterpret_cast<std::uint32_t*>(&g[REG_EDI])},
                        reinterpret_cast<std::uint32_t*>(&g[REG_EIP])};
    const bool trap = sig == SIGTRAP;
    // After int3 the pc is past the opcode.
    const auto address =
        trap ? *regs.pc - 1 : static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info->si_addr));
    if (g_handler && g_handler(trap ? FaultKind::kTrap : FaultKind::kAccess, regs, address)) return;
    const struct sigaction& previous = trap ? g_previous_trap : g_previous_segv;
    if (previous.sa_flags & SA_SIGINFO) {
        if (previous.sa_sigaction) return previous.sa_sigaction(sig, info, context);
    } else if (previous.sa_handler != SIG_DFL && previous.sa_handler != SIG_IGN && previous.sa_handler) {
        return previous.sa_handler(sig);
    }
    std::signal(sig, SIG_DFL);  // re-raised on return: the default crash
}

struct Fiber {
    ucontext_t context{};
    std::unique_ptr<std::uint8_t[]> stack;
};
Fiber g_fibers[kMaxFibers];

}  // namespace

bool MapFixed(std::uint32_t address, std::uint32_t size, const char* what) {
    void* want = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address));
    void* got = mmap(want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (got == want) return true;
    std::fprintf(stderr, "bof3: cannot map %s at 0x%08X: %s\n", what, address,
                 got == MAP_FAILED ? std::strerror(errno) : "the range is taken");
    if (got != MAP_FAILED) munmap(got, size);
    return false;
}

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
    return sigaction(SIGSEGV, &sa, &g_previous_segv) == 0 && sigaction(SIGTRAP, &sa, &g_previous_trap) == 0;
}

bool SetExecutable(std::uint32_t address, std::uint32_t size, bool executable) {
    constexpr std::uint32_t kPage = 0x1000u;
    const std::uint32_t first = address & ~(kPage - 1);
    const std::uint32_t end = (address + size + kPage - 1) & ~(kPage - 1);
    const int prot = PROT_READ | PROT_WRITE | (executable ? PROT_EXEC : 0);
    return mprotect(reinterpret_cast<void*>(static_cast<std::uintptr_t>(first)), end - first, prot) == 0;
}

bool CreateFiber(int index, FiberEntry entry, std::size_t stack_size) {
    if (index <= 0 || index >= kMaxFibers) return false;
    Fiber& f = g_fibers[index];
    if (!f.stack) f.stack = std::make_unique<std::uint8_t[]>(stack_size);
    getcontext(&f.context);
    f.context.uc_stack.ss_sp = f.stack.get();
    f.context.uc_stack.ss_size = stack_size;
    f.context.uc_link = nullptr;
    makecontext(&f.context, entry, 0);
    return true;
}

void SwitchToFiber(int from, int to) { swapcontext(&g_fibers[from].context, &g_fibers[to].context); }

}  // namespace bof3::os
