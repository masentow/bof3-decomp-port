// PsyQ 3.7 libsnd SEP/SEQ MIDI stream sequencer on top of PsyZ's decompiled voice manager.
// Voice note-on, pitch-bend, and volume/pan callbacks live in snd_voice.cpp.
#include "snd_voice.h"

#include <cstdint>

namespace {

constexpr std::uint8_t kStatusMask = 0xF0;
constexpr std::uint8_t kChannelMask = 0x0F;
constexpr std::uint8_t kMetaEvent = 0xFF;
constexpr std::uint8_t kMetaEndOfTrack = 0x2F;
constexpr std::uint8_t kMetaTempo = 0x51;
constexpr std::uint8_t kNrpnLoopStart = 20;
constexpr std::uint8_t kNrpnLoopEnd = 30;
constexpr std::uint8_t kNrpnMark = 40;
constexpr std::uint8_t kLoopInfinite = 0x7F;
constexpr int kMaxEventsPerTick = 512;

bool g_skip_next_delta;

void UpdateTimingFromTempo(struct SeqStruct* score, std::uint32_t us_per_quarter) {
    if (us_per_quarter == 0 || VBLANK_MINUS == 0) {
        return;
    }
    std::uint32_t bpm = 60000000U / us_per_quarter;
    if (us_per_quarter / 2U < 60000000U % us_per_quarter) {
        ++bpm;
    }
    score->tempo = static_cast<s32>(bpm);
    const std::uint32_t ticks = static_cast<std::uint32_t>(score->resolution) * bpm;
    if (ticks == 0) {
        return;
    }
    if (ticks * 10U < VBLANK_MINUS * 60U) {
        score->unk52 = score->unk54 = static_cast<s16>((VBLANK_MINUS * 600U) / ticks);
    } else {
        score->unk52 = -1;
        std::uint32_t step = (ticks * 10U) / (VBLANK_MINUS * 60U);
        if (VBLANK_MINUS * 30U < (ticks * 10U) % (VBLANK_MINUS * 60U)) {
            ++step;
        }
        score->unk54 = static_cast<s16>(step);
    }
    score->unk56 = score->unk54;
}

void DispatchStatus(short seq_access_num, short seq_num, struct SeqStruct* score) {
    using NoteFn = void (*)(short, short, unsigned char, unsigned char);
    using ByteFn = void (*)(short, short, unsigned char);
    using BendFn = void (*)(short, short);
    switch (score->running_status & kStatusMask) {
        case 0x80:
        case 0x90: {
            const std::uint8_t note = *score->seq_ptr++;
            const std::uint8_t vel = *score->seq_ptr++;
            const std::uint8_t effective = (score->running_status & kStatusMask) == 0x80 ? 0 : vel;
            if (SsFCALL.noteon) {
                reinterpret_cast<NoteFn>(SsFCALL.noteon)(seq_access_num, seq_num, note, effective);
            }
            break;
        }
        case 0xA0:
            score->seq_ptr += 2;
            break;
        case 0xB0: {
            const std::uint8_t cc = *score->seq_ptr++;
            if (SsFCALL.control[CC_NUMBER]) {
                reinterpret_cast<ByteFn>(SsFCALL.control[CC_NUMBER])(seq_access_num, seq_num, cc);
            } else {
                ++score->seq_ptr;
            }
            break;
        }
        case 0xC0: {
            const std::uint8_t prog = *score->seq_ptr++;
            if (SsFCALL.programchange) {
                reinterpret_cast<ByteFn>(SsFCALL.programchange)(seq_access_num, seq_num, prog);
            }
            break;
        }
        case 0xD0:
            ++score->seq_ptr;
            break;
        case 0xE0:
            if (SsFCALL.pitchbend) {
                reinterpret_cast<BendFn>(SsFCALL.pitchbend)(seq_access_num, seq_num);
            } else {
                score->seq_ptr += 2;
            }
            break;
        default:
            break;
    }
}

void DispatchMidiEvent(short seq_access_num, short seq_num) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    const std::uint8_t byte = *score->seq_ptr++;
    if (byte == kMetaEvent) {
        const std::uint8_t meta = *score->seq_ptr++;
        if (SsFCALL.metaevent) {
            reinterpret_cast<void (*)(short, short, unsigned char)>(SsFCALL.metaevent)(
                seq_access_num, seq_num, meta);
        }
        return;
    }
    if (byte & 0x80U) {
        score->running_status = byte;
        score->channel_idx = byte & kChannelMask;
    } else {
        --score->seq_ptr;  // running status: keep first data byte for the handler
    }
    DispatchStatus(seq_access_num, seq_num, score);
}

}  // namespace

extern "C" {

void _SsSeqPlay(short seq_access_num, short seq_num) {
    bof3::snd::EnsurePitchBendInit();
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    if (!score->seq_ptr || !(score->flags & SEQ_FLAG_1)) {
        return;
    }
    if (score->unk52 < 0) {
        score->delta_value -= score->unk54;
    } else if (--score->unk56 <= 0) {
        score->unk56 = score->unk54;
        --score->delta_value;
    }

    for (int guard = 0; guard < kMaxEventsPerTick && score->delta_value <= 0; ++guard) {
        if (!(score->flags & SEQ_FLAG_1)) {
            return;
        }
        g_skip_next_delta = false;
        DispatchMidiEvent(seq_access_num, seq_num);
        if (!(score->flags & SEQ_FLAG_1)) {
            return;
        }
        if (!g_skip_next_delta) {
            score->delta_value += _SsReadDeltaValue(seq_access_num, seq_num);
        }
    }
}

void _SsSetProgramChange(short seq_access_num, short seq_num, unsigned char prog) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    score->programs[score->channel_idx] = prog;
}

void _SsGetMetaEvent(short seq_access_num, short seq_num, unsigned char meta) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    if (meta == kMetaEndOfTrack) {
        if (*score->seq_ptr == 0) {
            ++score->seq_ptr;
        }
        if (score->l_count == 0 || score->l_count > 1) {
            if (score->l_count > 1) {
                --score->l_count;
            }
            score->seq_ptr = score->read_pos;
            score->delta_value = score->unk84;
            g_skip_next_delta = true;
        } else {
            _SsVmSeqKeyOff(bof3::snd::PackSeqId(seq_access_num, seq_num));
            score->flags = 0;
        }
        return;
    }
    if (meta == kMetaTempo) {
        const std::uint32_t t0 = *score->seq_ptr++;
        const std::uint32_t t1 = *score->seq_ptr++;
        const std::uint32_t t2 = *score->seq_ptr++;
        UpdateTimingFromTempo(score, (t0 << 16) | (t1 << 8) | t2);
    }
}

void _SsSetControlChange(short seq_access_num, short seq_num, unsigned char cc) {
    const std::uint8_t val = *bof3::snd::Score(seq_access_num, seq_num)->seq_ptr++;

    static constexpr struct {
        std::uint8_t cc;
        int slot;
    } kMap[] = {
        {6, CC_DATAENTRY}, {7, CC_MAINVOL}, {10, CC_PANPOT}, {11, CC_EXPRESSION}, {64, CC_DAMPER},
        {98, CC_NRPN1},    {99, CC_NRPN2},  {100, CC_RPN1},  {101, CC_RPN2},
    };

    for (const auto& entry : kMap) {
        if (entry.cc == cc && SsFCALL.control[entry.slot]) {
            reinterpret_cast<void (*)(short, short, unsigned char)>(SsFCALL.control[entry.slot])(
                seq_access_num, seq_num, val);
            return;
        }
    }
}

void _SsContNrpn2(short seq_access_num, short seq_num, unsigned char val) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    if (val == kNrpnLoopStart || val == kNrpnMark) {
        score->fn_idx = val;
    } else if (val == kNrpnLoopEnd && score->loop_pos &&
               (score->unk1B == kLoopInfinite || score->unk1B > 1)) {
        if (score->unk1B != kLoopInfinite) {
            --score->unk1B;
        }
        score->seq_ptr = score->loop_pos;
    }
}

void _SsContDataEntry(short seq_access_num, short seq_num, unsigned char val) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    if (score->fn_idx == kNrpnLoopStart) {
        score->loop_pos = score->seq_ptr;
        score->unk1B = val;
    } else if (score->fn_idx == kNrpnMark && seq_access_num >= 0 && seq_access_num < 32 &&
               seq_num >= 0 && seq_num < 16 && _SsMarkCallback[seq_access_num][seq_num]) {
        _SsMarkCallback[seq_access_num][seq_num](seq_access_num, seq_num, val);
    }
    score->fn_idx = 0;
}

void _SsContNrpn1(short /*a*/, short /*b*/, unsigned char /*c*/) {}

void _SsContRpn1(short /*a*/, short /*b*/, unsigned char /*c*/) {}

void _SsContRpn2(short /*a*/, short /*b*/, unsigned char /*c*/) {}

void _SsSndTempo(short /*a*/, short /*b*/) {}

void SsSetMarkCallback(short access_num, short seq_num, SndSsMarkCallbackProc proc) {
    if (access_num >= 0 && access_num < 32 && seq_num >= 0 && seq_num < 16) {
        _SsMarkCallback[access_num][seq_num] = proc;
    }
}

void SsSeqSetDecrescendo(short seq_access_num, short vol, long v_time) {
    _SsSndSetVolData(seq_access_num, 0, vol, static_cast<int>(v_time));
    bof3::snd::Score(seq_access_num, 0)->flags |= SEQ_FLAG_20;
}

void SsSepSetDecrescendo(short seq_access_num, short seq_num, short vol, long v_time) {
    _SsSndSetVolData(seq_access_num, seq_num, vol, static_cast<int>(v_time));
    bof3::snd::Score(seq_access_num, seq_num)->flags |= SEQ_FLAG_20;
}

}  // extern "C"
