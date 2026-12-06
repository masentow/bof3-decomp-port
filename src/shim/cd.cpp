// CD sector interrupts. On the console the drive raises DataReady for every sector of a
// CdlReadN and libcd calls the ready callback from the interrupt; the game streams its
// archives from that callback (CD_OnReady). PsyZ serves data reads by polling (CdReady,
// CdGetSector) and raises no per-sector interrupt, so the port delivers them once per
// frame at the drive's rate.
#include "shim/cd.h"

#include <chrono>

extern "C" {
typedef void (*CdlCB)(unsigned char, unsigned char*);
CdlCB CdReadyCallback(CdlCB func);
int CdReady(int mode, unsigned char* result);
}

namespace bof3 {

namespace {

constexpr int kCdlDataReady = 1;
constexpr double kSectorsPerSecond = 150.0;  // double speed (CdlModeSpeed), 2048-byte sectors
constexpr int kMaxSectorsPerCall = 16;        // after a stall, catch up gradually

}  // namespace

void DeliverCdSectors() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last = Clock::now();
    static double budget = 0.0;

    Clock::time_point now = Clock::now();
    budget += std::chrono::duration<double>(now - last).count() * kSectorsPerSecond;
    last = now;
    if (budget > kMaxSectorsPerCall) budget = kMaxSectorsPerCall;

    while (budget >= 1.0) {
        CdlCB ready = CdReadyCallback(nullptr);
        CdReadyCallback(ready);
        unsigned char result[8] = {};
        if (!ready || CdReady(1, result) != kCdlDataReady) {
            budget = 0.0;
            return;
        }
        budget -= 1.0;
        ready(kCdlDataReady, result);
    }
}

}  // namespace bof3
