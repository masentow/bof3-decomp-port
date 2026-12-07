// The only OS-specific code a release build needs: PS1 memory at its console addresses and
// the page protection the entry thunks need. SDL3 has no equivalent (it allocates memory
// wherever the C library does, and has no page protection), so each OS gets one small file
// (memory_posix.cpp, memory_windows.cpp). Everything else is SDL3, PsyZ or standard C++.
#pragma once

#include <cstdint>

namespace bof3::os {

// Maps `size` bytes read/write, not executable, at exactly `address`. False when the range
// is taken; the reason is logged.
bool MapFixed(std::uint32_t address, std::uint32_t size, const char* what);

// Lets the CPU run (or stops it running) the mapped pages that hold [address, address + size).
bool SetExecutable(std::uint32_t address, std::uint32_t size, bool executable);

}  // namespace bof3::os
