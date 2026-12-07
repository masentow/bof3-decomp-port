// Windows x86: VirtualAlloc at fixed addresses (the executable is large-address-aware so
// 0x80000000 is user space) and a vectored exception handler (DEP makes calls into RAM fault).
#include "platform/os.h"

#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace bof3::os {

namespace {

FaultHandler g_handler;

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
    EXCEPTION_RECORD* rec = info->ExceptionRecord;
    const bool trap = rec->ExceptionCode == EXCEPTION_BREAKPOINT;
    const bool access = rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2;
    if (!g_handler || !(trap || access)) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = info->ContextRecord;
    FaultRegisters regs{{reinterpret_cast<std::uint32_t*>(&c->Eax), reinterpret_cast<std::uint32_t*>(&c->Ecx),
                         reinterpret_cast<std::uint32_t*>(&c->Edx), reinterpret_cast<std::uint32_t*>(&c->Ebx),
                         reinterpret_cast<std::uint32_t*>(&c->Esp), reinterpret_cast<std::uint32_t*>(&c->Ebp),
                         reinterpret_cast<std::uint32_t*>(&c->Esi), reinterpret_cast<std::uint32_t*>(&c->Edi)},
                        reinterpret_cast<std::uint32_t*>(&c->Eip)};
    const auto address = static_cast<std::uint32_t>(trap ? reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress)
                                                         : rec->ExceptionInformation[1]);
    return g_handler(trap ? FaultKind::kTrap : FaultKind::kAccess, regs, address) ? EXCEPTION_CONTINUE_EXECUTION
                                                                                  : EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

bool MapFixed(std::uint32_t address, std::uint32_t size, const char* what) {
    void* want = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address));
    void* got = VirtualAlloc(want, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (got == want) return true;
    std::fprintf(stderr, "bof3: cannot map %s at 0x%08X (error %lu)\n", what, address, GetLastError());
    if (got) VirtualFree(got, 0, MEM_RELEASE);
    return false;
}

bool SetExecutable(std::uint32_t address, std::uint32_t size, bool executable) {
    DWORD old = 0;
    return VirtualProtect(reinterpret_cast<void*>(static_cast<std::uintptr_t>(address)), size,
                          executable ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &old) != 0;
}

bool InstallFaultHandler(FaultHandler handler) {
    g_handler = handler;
    return AddVectoredExceptionHandler(1, OnException) != nullptr;
}

}  // namespace bof3::os
