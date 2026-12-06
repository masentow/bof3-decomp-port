// Tables generated from the decomp at build time: every program image and its functions
// (tools/gen_dispatch.py) and the disc layout with the hashes that identify the release
// (tools/gen_disc_layout.py, from config/disc.toml). No game bytes, only addresses, sizes
// and hashes.
#pragma once

#include <span>

#include "platform/disc_source.h"
#include "platform/overlay_registry.h"

namespace bof3::generated {

extern const std::span<const ProgramImage> kProgramImages;
extern const std::span<const LayoutFile> kDiscLayout;
extern const DiscIdentity kDiscIdentity;

}  // namespace bof3::generated
