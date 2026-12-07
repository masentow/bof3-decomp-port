// Windows x86: a vectored exception handler (DEP makes calls into RAM fault).
#include <cstdint>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "dev/fault.h"

namespace bof3::dev {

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

bool InstallFaultHandler(FaultHandler handler) {
    g_handler = handler;
    return AddVectoredExceptionHandler(1, OnException) != nullptr;
}

}  // namespace bof3::dev
