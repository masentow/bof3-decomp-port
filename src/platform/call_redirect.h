// What happens when game code reaches memory the port did not prepare:
//  - a call into a window whose image is not installed yet (the game loaded it since the
//    last Refresh): installs it and resumes, counted as a fallback hit;
//  - a call to a function with no native body, a jump into the middle of a function, a
//    call to code no image holds: one line naming the function, its address and the
//    caller, then exit status 3;
//  - a read or write through a low pointer (KUSEG, the null page): moved to the KSEG0
//    mirror of RAM, as on the console.
#pragma once

#include <cstddef>

namespace bof3 {

class OverlayRegistry;

// Installs the fault and trap handler. `on_exit` runs before an unserved call ends the process.
bool InstallCallRedirect(OverlayRegistry& registry, void (*on_exit)());

// Calls that reached an image before Refresh had installed it.
std::size_t FallbackHits();

}  // namespace bof3
