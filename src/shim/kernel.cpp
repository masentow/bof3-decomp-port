// BIOS kernel calls the game makes that PsyZ does not serve: cooperative threads, the
// stack-pointer calls and the critical-section names PsyZ prefixes.
//
// The game runs four cooperative threads (SYS_ThreadRun): OpenTh creates one, ChangeTh
// switches to it, and ChangeTh(0xFF000000) switches back to the main thread. Threads
// here are fibers with native stacks; the PS1 stack addresses the game passes (0x200
// bytes in RAM) are ignored, as is the gp register value.
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>

#if !defined(_WIN32)
#include <ucontext.h>
#endif

extern "C" {
void PS1_EnterCriticalSection(void);
void PS1_ExitCriticalSection(void);
}

namespace {

constexpr std::uint32_t kThreadIdBase = 0xFF000000u;  // PsyQ: 0xFF000000 | TCB index; 0 is main
constexpr std::size_t kMaxThreads = 8;
constexpr std::size_t kStackSize = 512 * 1024;

#if !defined(_WIN32)

struct Fiber {
    ucontext_t context{};
    std::unique_ptr<std::uint8_t[]> stack;
    long (*entry)() = nullptr;
    bool open = false;
};

std::array<Fiber, kMaxThreads> g_fibers;
std::size_t g_current = 0;

void SwitchTo(std::size_t index) {
    if (index == g_current) return;
    std::size_t from = g_current;
    g_current = index;
    swapcontext(&g_fibers[from].context, &g_fibers[index].context);
}

// A PS1 thread entry never returns; if one does, park it and go back to main.
void FiberMain() {
    Fiber& self = g_fibers[g_current];
    self.entry();
    self.open = false;
    for (;;) SwitchTo(0);
}

#endif

}  // namespace

extern "C" {

void EnterCriticalSection(void) { PS1_EnterCriticalSection(); }
void ExitCriticalSection(void) { PS1_ExitCriticalSection(); }

#if !defined(_WIN32)

unsigned long OpenTh(long (*func)(), unsigned long /*sp*/, unsigned long /*gp*/) {
    g_fibers[0].open = true;
    for (std::size_t i = 1; i < kMaxThreads; ++i) {
        Fiber& f = g_fibers[i];
        if (f.open || i == g_current) continue;
        if (!f.stack) f.stack = std::make_unique<std::uint8_t[]>(kStackSize);
        getcontext(&f.context);
        f.context.uc_stack.ss_sp = f.stack.get();
        f.context.uc_stack.ss_size = kStackSize;
        f.context.uc_link = nullptr;
        f.entry = func;
        f.open = true;
        makecontext(&f.context, FiberMain, 0);
        return kThreadIdBase | static_cast<unsigned long>(i);
    }
    std::fprintf(stderr, "bof3: OpenTh: no free thread\n");
    return 0xFFFFFFFFul;
}

int CloseTh(unsigned long thread) {
    std::size_t index = thread & 0xFFFFu;
    if (index == 0 || index >= kMaxThreads) return 0;
    g_fibers[index].open = false;  // its stack is reused by a later OpenTh, never while it runs
    return 1;
}

int ChangeTh(unsigned long thread) {
    std::size_t index = thread & 0xFFFFu;
    if (index >= kMaxThreads || (index != 0 && !g_fibers[index].open)) return 0;
    SwitchTo(index);
    return 1;
}

#endif

// Area_SceneDraw moves the stack into the 1 KB scratchpad for a speed-up the host does
// not need; the native stack stays.
unsigned long GetSp(void) { return 0; }
unsigned long SetSp(unsigned long) { return 0; }

}  // extern "C"
