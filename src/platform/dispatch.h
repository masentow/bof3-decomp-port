// Calls through PS1 code addresses. Retail data holds MIPS function addresses (handler
// tables, overlay headers); RAM is mapped without execute, so such a call faults, and
// the handler resumes at the native body of the function at that address.
#pragma once

#include <cstdint>

namespace bof3 {

struct DispatchEntry {
    std::uint32_t address;  // PS1 entry address
    std::uint32_t size;     // bytes of MIPS code in the retail image
    const char* name;
    const void* native;     // equals the PS1 address when the function has no native body
};

// The functions of the executable and GAME.EMI#0, generated from the decomp.
extern const DispatchEntry kResidentEntries[];
extern const unsigned kResidentEntryCount;

// Installs the fault handler. Call once, before the game runs.
bool InstallDispatcher();

// The entry for a PS1 code address, or nullptr.
const DispatchEntry* FindEntry(std::uint32_t address);

}  // namespace bof3
