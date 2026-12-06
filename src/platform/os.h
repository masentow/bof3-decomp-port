// The only OS-specific code in the port: memory at fixed addresses, the fault hook that
// redirects calls through PS1 addresses, and fibers for the game's cooperative threads.
// One implementation per OS (os_posix.cpp, os_windows.cpp); everything else uses SDL3 and
// standard C++.
#pragma once

#include <cstddef>
#include <cstdint>

namespace bof3::os {

// Maps `size` bytes read/write, not executable, at exactly `address`. False when the range
// is taken; the reason is logged.
bool MapFixed(std::uint32_t address, std::uint32_t size, const char* what);

// Lets the CPU run (or stops it running) the mapped pages that hold [address, address + size).
bool SetExecutable(std::uint32_t address, std::uint32_t size, bool executable);

// The x86 registers a fault handler may read and change, in ModRM order
// (eax, ecx, edx, ebx, esp, ebp, esi, edi), and the faulting instruction.
struct FaultRegisters {
    std::uint32_t* gpr[8];
    std::uint32_t* pc;
};

enum class FaultKind {
    kAccess,  // a read, write or execute the mapping does not allow; `address` is the target
    kTrap,    // a trap opcode ran; `address` is the opcode's own address
};

// Returns true when it changed the registers so the program can resume.
using FaultHandler = bool (*)(FaultKind kind, FaultRegisters& regs, std::uint32_t address);

// Installs `handler` for access violations and traps. Faults it declines crash as usual.
bool InstallFaultHandler(FaultHandler handler);

// Cooperative fibers on the calling thread. Fiber 0 is the thread itself.
using FiberEntry = void (*)();
bool CreateFiber(int index, FiberEntry entry, std::size_t stack_size);
void SwitchToFiber(int from, int to);
inline constexpr int kMaxFibers = 8;

}  // namespace bof3::os
