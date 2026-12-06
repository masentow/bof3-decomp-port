// Tables generated from the decomp at build time: every game function by PS1 address
// (tools/gen_dispatch.py) and the disc layout with the hashes that identify the release
// (tools/gen_disc_layout.py, from config/disc.toml). No game bytes, only addresses, sizes
// and hashes.
#pragma once

#include <span>

#include "platform/call_redirect.h"
#include "platform/disc_source.h"

namespace bof3::generated {

extern const std::span<const DispatchEntry> kGameFunctions;
extern const std::span<const LayoutFile> kDiscLayout;
extern const DiscIdentity kDiscIdentity;

}  // namespace bof3::generated
