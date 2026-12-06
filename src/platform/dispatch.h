// Calls through PS1 code addresses. Retail data holds MIPS function addresses (handler
// tables, overlay headers); RAM is mapped without execute, so such a call faults, and
// the handler resumes at the native body of the function at that address. Overlays share
// load windows, so several entries can hold one address; the one whose retail bytes are
// in RAM is the image the game loaded.
#pragma once

#include <cstdint>

namespace bof3 {

struct DispatchEntry {
    std::uint32_t address;  // PS1 entry address
    std::uint32_t size;     // bytes of MIPS code in the retail image
    std::uint32_t hash;     // FNV-1a of those bytes; 0 when no other image shares the address
    const char* name;
    const void* native;     // equals the PS1 address when the function has no native body
};

// Every game function, sorted by address; generated from the decomp (tools/gen_dispatch.py).
extern const DispatchEntry kDispatchEntries[];
extern const unsigned kDispatchEntryCount;

// Installs the fault handler. Call once, before the game runs.
bool InstallDispatcher();

// The entry for the function loaded at a PS1 code address, or nullptr.
const DispatchEntry* FindEntry(std::uint32_t address);

}  // namespace bof3
