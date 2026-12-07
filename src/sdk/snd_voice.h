// Internal helpers shared between the libsnd MIDI sequencer and voice-control modules.
#pragma once

#include <cstdint>

extern "C" {
#include <common.h>
#include <libsnd.h>
#undef STATIC_ASSERT
#define STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#include "libsnd_private.h"
}

namespace bof3::snd {

inline short PackSeqId(short seq_access_num, short seq_num) {
    return static_cast<short>((seq_access_num & 0xFF) | ((seq_num & 0xFF) << 8));
}

inline struct SeqStruct* Score(short seq_access_num, short seq_num) {
    return &_ss_score[seq_access_num][seq_num];
}

void EnsurePitchBendInit();

}  // namespace bof3::snd
