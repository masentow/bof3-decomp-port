// Windows x86: VirtualAlloc at fixed addresses (the executable is large-address-aware so
// 0x80000000 is user space), a vectored exception handler (DEP makes calls into RAM fault),
// Win32 fibers.
#include "platform/os.h"

#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace bof3::os {

namespace {

FaultHandler g_handler;
void* g_fibers[kMaxFibers];
FiberEntry g_entries[kMaxFibers];

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
    EXCEPTION_RECORD* rec = info->ExceptionRecord;
    if (rec->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || rec->NumberParameters < 2 || !g_handler)
        return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = info->ContextRecord;
    FaultRegisters regs{{reinterpret_cast<std::uint32_t*>(&c->Eax), reinterpret_cast<std::uint32_t*>(&c->Ecx),
                         reinterpret_cast<std::uint32_t*>(&c->Edx), reinterpret_cast<std::uint32_t*>(&c->Ebx),
                         reinterpret_cast<std::uint32_t*>(&c->Esp), reinterpret_cast<std::uint32_t*>(&c->Ebp),
                         reinterpret_cast<std::uint32_t*>(&c->Esi), reinterpret_cast<std::uint32_t*>(&c->Edi)},
                        reinterpret_cast<std::uint32_t*>(&c->Eip)};
    auto address = static_cast<std::uint32_t>(rec->ExceptionInformation[1]);
    return g_handler(regs, address) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

void WINAPI FiberStart(void* param) { g_entries[reinterpret_cast<std::uintptr_t>(param)](); }

}  // namespace

bool MapFixed(std::uint32_t address, std::uint32_t size, const char* what) {
    void* want = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address));
    void* got = VirtualAlloc(want, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (got == want) return true;
    std::fprintf(stderr, "bof3: cannot map %s at 0x%08X (error %lu)\n", what, address, GetLastError());
    if (got) VirtualFree(got, 0, MEM_RELEASE);
    return false;
}

bool InstallFaultHandler(FaultHandler handler) {
    g_handler = handler;
    return AddVectoredExceptionHandler(1, OnException) != nullptr;
}

bool CreateFiber(int index, FiberEntry entry, std::size_t stack_size) {
    if (index <= 0 || index >= kMaxFibers) return false;
    if (!g_fibers[0]) g_fibers[0] = ConvertThreadToFiber(nullptr);
    if (g_fibers[index]) DeleteFiber(g_fibers[index]);
    g_entries[index] = entry;
    g_fibers[index] = ::CreateFiber(stack_size, FiberStart, reinterpret_cast<void*>(static_cast<std::uintptr_t>(index)));
    return g_fibers[index] != nullptr;
}

void SwitchToFiber(int /*from*/, int to) { ::SwitchToFiber(g_fibers[to]); }

}  // namespace bof3::os
