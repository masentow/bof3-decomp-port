// Calls through PS1 code addresses. Retail data holds MIPS function addresses (handler
// tables, overlay headers); RAM is mapped without execute, so such a call faults, and the
// redirect resumes at the native body of the function at that address. Overlays share load
// windows, so several entries can hold one address; the one whose retail bytes are in RAM
// is the image the game loaded. Game accesses through low pointers (KUSEG, the null page)
// are moved to the KSEG0 mirror of RAM.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace bof3 {

struct DispatchEntry {
    std::uint32_t address;  // PS1 entry address
    std::uint32_t size;     // bytes of MIPS code in the retail image
    std::uint32_t hash;     // FNV-1a of those bytes; 0 when no other image shares the address
    const char* name;
    const void* native;     // equals the PS1 address when the function has no native body
};

// The table to serve, sorted by address (generated: tools/gen_dispatch.py).
void SetDispatchTable(std::span<const DispatchEntry> table);

// The entry for the function loaded at a PS1 code address, or nullptr.
const DispatchEntry* FindEntry(std::uint32_t address);

// Installs the fault handler. Call once, before the game runs. A call the port cannot serve
// prints what was called and from where, runs `on_exit` and ends the process (status 3).
bool InstallCallRedirect(void (*on_exit)());

// The table's functions with no native body (their units do not compile yet).
std::vector<const DispatchEntry*> MissingBodies();

}  // namespace bof3
