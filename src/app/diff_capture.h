// `--diff NAME[:N]`: the state before and after one native call, for tools/reference's
// differential test (docs/observe.md).
#pragma once

#include "core/options.h"
#include "core/overlay_registry.h"

#include <span>

namespace bof3 {

// Arms the capture the options ask for. False (after saying why) when it cannot.
bool ArmDiffCapture(const Options& options, std::span<const ProgramImage> images,
                    const OverlayRegistry& registry);

}  // namespace bof3
