// Captures one call of a native game function for the differential test: a trap at its entry
// reads the PS1 arguments and calls `on_entry`; a trap at its return address reads the result
// and calls `on_return`. tools/reference runs the retail MIPS from the same state and compares.
#pragma once

#include <array>
#include <cstdint>

namespace bof3::dev {

struct DiffCall {
    const void* native;  // the function's native entry
    unsigned nth;  // which call to capture, from 1
    bool (*set_executable)(std::uint32_t address, std::uint32_t size, bool executable);
    void (*on_entry)(const std::array<std::uint32_t, 4>& args);
    void (*on_return)(std::uint32_t result);
};

// Arms the entry trap. False when the code page cannot be made writable.
bool ArmDiff(const DiffCall& call);

struct FaultRegisters;

// The call_redirect trap handler asks this first; true when the trap at `address` was ours.
bool OnDiffTrap(FaultRegisters& regs, std::uint32_t address);

}  // namespace bof3::dev
