// BIOS kernel calls the game makes that PsyZ does not serve: cooperative threads, the
// stack-pointer calls and the critical-section names PsyZ prefixes.
//
// The game runs four cooperative threads (SYS_ThreadRun): OpenTh creates one, ChangeTh
// switches to it, and ChangeTh(0xFF000000) switches back to the main thread. Threads here
// are fibers with native stacks; the PS1 stack addresses and gp the game passes are ignored.
#include <cstdint>
#include <cstdio>

#include "platform/os.h"

extern "C" {
void PS1_EnterCriticalSection(void);
void PS1_ExitCriticalSection(void);
}

namespace {

constexpr std::uint32_t kThreadIdBase = 0xFF000000u;  // PsyQ: 0xFF000000 | TCB index; 0 is main
constexpr std::size_t kStackSize = 512 * 1024;

long (*g_entry[bof3::os::kMaxFibers])();
bool g_open[bof3::os::kMaxFibers];
int g_current;

void SwitchTo(int index) {
    if (index == g_current) return;
    int from = g_current;
    g_current = index;
    bof3::os::SwitchToFiber(from, index);
}

// A PS1 thread entry never returns; if one does, park it and go back to main.
void FiberMain() {
    int self = g_current;
    g_entry[self]();
    g_open[self] = false;
    for (;;) SwitchTo(0);
}

}  // namespace

extern "C" {

void EnterCriticalSection(void) { PS1_EnterCriticalSection(); }
void ExitCriticalSection(void) { PS1_ExitCriticalSection(); }

unsigned long OpenTh(long (*func)(), unsigned long /*sp*/, unsigned long /*gp*/) {
    g_open[0] = true;
    for (int i = 1; i < bof3::os::kMaxFibers; ++i) {
        if (g_open[i] || i == g_current) continue;
        g_entry[i] = func;
        if (!bof3::os::CreateFiber(i, FiberMain, kStackSize)) break;
        g_open[i] = true;
        return kThreadIdBase | static_cast<unsigned long>(i);
    }
    std::fprintf(stderr, "bof3: OpenTh: no free thread\n");
    return 0xFFFFFFFFul;
}

int CloseTh(unsigned long thread) {
    unsigned index = thread & 0xFFFFu;
    if (index == 0 || index >= bof3::os::kMaxFibers) return 0;
    g_open[index] = false;  // its fiber is rebuilt by a later OpenTh, never while it runs
    return 1;
}

int ChangeTh(unsigned long thread) {
    unsigned index = thread & 0xFFFFu;
    if (index >= bof3::os::kMaxFibers || (index != 0 && !g_open[index])) return 0;
    SwitchTo(static_cast<int>(index));
    return 1;
}

// Area_SceneDraw moves the stack into the 1 KB scratchpad for a speed-up the host does not
// need; the native stack stays.
unsigned long GetSp(void) { return 0; }
unsigned long SetSp(unsigned long) { return 0; }

}  // extern "C"
