// A run observed without a display: frames counted, shots, the images installed in order, a
// hang watchdog and one JSON report at every way out (docs/observe.md).
#pragma once

#include "core/options.h"
#include "core/overlay_registry.h"

#include <span>

namespace bof3::observe {

inline constexpr int kReached = 0;
inline constexpr int kTimeout = 2;

// Starts observing: the artifact folder, the log copy, the hang watchdog. Call before SDL starts.
void Start(const Options& options, std::span<const ProgramImage> images);

// Once per frame, on the game's thread: timing, shots, the frame limit.
void OnFrame();

// After the registry installed or forgot images: records the newly installed ones.
void OnImagesChanged(const OverlayRegistry& registry);

// Writes the report and ends the process with `status`.
[[noreturn]] void Finish(int status, const char* reason);

// Writes the report if one was asked for; the caller ends the process.
void WriteReport(int status, const char* reason);

}  // namespace bof3::observe
