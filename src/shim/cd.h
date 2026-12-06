// CD sector interrupts PsyZ does not raise (see cd.cpp).
#pragma once

namespace bof3 {

// Calls the game's CdReadyCallback for each data sector due since the last call.
void DeliverCdSectors();

}  // namespace bof3
