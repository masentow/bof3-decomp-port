// PsyQ 3.7 libsnd voice note-on, pitch-bend, and volume/pan control callbacks on PsyZ's VM.
#include "snd_voice.h"

#include <algorithm>
#include <cstdint>

namespace {

constexpr int kMaxSeqSlots = 32;
constexpr int kMaxChannels = 16;
constexpr int kPitchCenter = 64;
constexpr int kFinePerSemitone = 128;

std::uint8_t g_pitch_bend[kMaxSeqSlots][kMaxChannels];
bool g_pitch_bend_init;

// Computes PS1 SPU pitch with channel pitch bend applied via PsyZ's note2pitch2 table.
std::uint16_t BentPitch(int note, int bend, const VagAtr& tone) {
    int offset = 0;
    if (bend > kPitchCenter && tone.pbmax > 0) {
        offset = ((bend - kPitchCenter) * static_cast<int>(tone.pbmax) * kFinePerSemitone) / 63;
    } else if (bend < kPitchCenter && tone.pbmin > 0) {
        offset = -((kPitchCenter - bend) * static_cast<int>(tone.pbmin) * kFinePerSemitone) / 64;
    }
    int semi = offset / kFinePerSemitone;
    int fine = offset % kFinePerSemitone;
    if (fine < 0) {
        fine += kFinePerSemitone;
        --semi;
    }
    const int target = std::clamp(note + semi, 0, 127);
    return note2pitch2(static_cast<unsigned short>(target), static_cast<unsigned short>(fine));
}

void KeyOnTone(struct SeqStruct* score, short seq_sep_no, std::uint8_t prog, std::uint8_t note,
               std::uint8_t vel, int tone_idx, std::uint8_t bend) {
    const VagAtr& tn = _svm_tn[_svm_cur.fake_program * 16 + tone_idx];
    if (tn.vag == 0 || note < tn.min || note > tn.max) {
        return;
    }
    _svm_cur.tone = static_cast<char>(tone_idx);
    _svm_cur.tone_prior = static_cast<char>(tn.prior);
    _svm_cur.tone_vag_idx = static_cast<short>(tn.vag);
    _svm_cur.tone_vol = static_cast<char>(tn.vol);
    _svm_cur.tone_pan = static_cast<char>(tn.pan);
    _svm_cur.tone_center = static_cast<char>(tn.center);
    _svm_cur.tone_shift = tn.shift;
    _svm_cur.tone_mode = tn.mode;
    _svm_cur.tone_min = static_cast<char>(tn.min);
    _svm_cur.tone_max = static_cast<char>(tn.max);

    const char v = _SsVmAlloc(0);
    if (v < 0 || v >= _SsVmMaxVoice) {
        return;
    }
    _svm_cur.voice = v;
    struct SpuVoice& slot = _svm_voice[static_cast<int>(v)];
    slot.seq_sep_no = seq_sep_no;
    slot.vabId = score->vab_id;
    slot.fake_program = _svm_cur.fake_program;
    slot.prog = prog;
    slot.vag_idx = static_cast<s16>(tn.vag);
    slot.tone = static_cast<s16>(tone_idx);
    slot.note = static_cast<s16>(note);
    slot.voll1 = static_cast<s16>(vel);
    slot.pan = static_cast<char>(score->panpot[score->channel_idx]);
    slot.unk1b = 1;
    slot.unk2 = 0;

    _SsVmDoAllocate();
    _SsVmKeyOnNow(1, BentPitch(note, bend, tn));
}

}  // namespace

namespace bof3::snd {

void EnsurePitchBendInit() {
    if (g_pitch_bend_init) {
        return;
    }
    for (auto& slot : g_pitch_bend) {
        for (std::uint8_t& bend : slot) {
            bend = kPitchCenter;
        }
    }
    g_pitch_bend_init = true;
}

}  // namespace bof3::snd

extern "C" {

void _SsNoteOn(short seq_access_num, short seq_num, unsigned char note, unsigned char voll) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    const std::uint8_t ch = score->channel_idx;
    if (score->channel_mute & (1 << ch)) {
        return;
    }
    const short seq_sep_no = bof3::snd::PackSeqId(seq_access_num, seq_num);
    const std::uint8_t prog = score->programs[ch];
    if (voll == 0) {
        for (int v = 0; v < _SsVmMaxVoice; ++v) {
            const struct SpuVoice& voice = _svm_voice[v];
            if (voice.unk1b != 0 && voice.seq_sep_no == seq_sep_no &&
                voice.vabId == score->vab_id && voice.prog == prog && voice.note == note) {
                _svm_cur.voice = static_cast<short>(v);
                _SsVmKeyOffNow(0);
            }
        }
        return;
    }
    if (_SsVmVSetUp(score->vab_id, prog) != 0) {
        return;
    }

    _svm_cur.seq_sep_no = seq_sep_no;
    _svm_cur.note = static_cast<char>(note);
    _svm_cur.fine = 0;
    _svm_cur.volume = static_cast<char>((static_cast<int>(voll) * score->vol[ch]) / 127);
    _svm_cur.pan = static_cast<char>(score->panpot[ch]);
    _svm_cur.mvol = static_cast<char>(_svm_pg[prog].mvol);
    _svm_cur.mpan = static_cast<char>(_svm_pg[prog].mpan);
    _svm_cur.prog_tones = static_cast<char>(_svm_pg[prog].tones);
    const std::uint8_t bend =
        seq_access_num < kMaxSeqSlots ? g_pitch_bend[seq_access_num][ch] : kPitchCenter;
    for (int t = 0; t < 16; ++t) {
        KeyOnTone(score, seq_sep_no, prog, note, voll, t, bend);
    }
}

void _SsSetPitchBend(short seq_access_num, short seq_num) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    ++score->seq_ptr;  // LSB unused by PsyQ's 7-bit bend precision
    const std::uint8_t msb = *score->seq_ptr++;
    const std::uint8_t ch = score->channel_idx;
    if (seq_access_num >= 0 && seq_access_num < kMaxSeqSlots) {
        g_pitch_bend[seq_access_num][ch] = msb;
    }
    const short seq_sep_no = bof3::snd::PackSeqId(seq_access_num, seq_num);
    const std::uint8_t prog = score->programs[ch];
    if (_SsVmVSetUp(score->vab_id, prog) != 0) {
        return;
    }
    for (int v = 0; v < _SsVmMaxVoice; ++v) {
        const struct SpuVoice& slot = _svm_voice[v];
        if (slot.unk1b == 0 || slot.seq_sep_no != seq_sep_no || slot.vabId != score->vab_id ||
            slot.prog != prog) {
            continue;
        }
        _svm_cur.fake_program = static_cast<char>(slot.fake_program);
        _svm_cur.tone = static_cast<char>(slot.tone);
        const VagAtr& tn = _svm_tn[slot.fake_program * 16 + slot.tone];
        reinterpret_cast<std::uint16_t*>(_svm_sreg_buf)[v * 8 + 2] = BentPitch(slot.note, msb, tn);
        _svm_sreg_dirty[v] |= 4;
    }
}

void _SsContMainVol(short seq_access_num, short seq_num, unsigned char vol) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    score->vol[score->channel_idx] = vol;
    if (_SsVmVSetUp(score->vab_id, score->programs[score->channel_idx]) == 0) {
        _SsVmSetSeqVol(bof3::snd::PackSeqId(seq_access_num, seq_num), score->voll, score->volr, 1);
    }
}

void _SsContPanpot(short seq_access_num, short seq_num, unsigned char pan) {
    struct SeqStruct* score = bof3::snd::Score(seq_access_num, seq_num);
    const std::uint8_t ch = score->channel_idx;
    score->panpot[ch] = pan;
    const short seq_sep_no = bof3::snd::PackSeqId(seq_access_num, seq_num);
    for (int v = 0; v < _SsVmMaxVoice; ++v) {
        if (_svm_voice[v].seq_sep_no == seq_sep_no && _svm_voice[v].prog == score->programs[ch]) {
            _svm_voice[v].pan = static_cast<char>(pan);
        }
    }
    if (_SsVmVSetUp(score->vab_id, score->programs[ch]) == 0) {
        _SsVmSetSeqVol(seq_sep_no, score->voll, score->volr, 1);
    }
}

void _SsContExpression(short seq_access_num, short seq_num, unsigned char vol) {
    _SsContMainVol(seq_access_num, seq_num, vol);
}

void _SsContDamper(short /*seq_access_num*/, short /*seq_num*/, unsigned char val) {
    _svm_damper = val >= 64 ? 0x001F : 0;
}

void _SsVmGetSeqVol(short seq_sep_no, short* voll, short* volr) {
    const struct SeqStruct* score = &_ss_score[seq_sep_no & 0xFF][(seq_sep_no >> 8) & 0xFF];
    *voll = static_cast<short>(score->voll);
    *volr = static_cast<short>(score->volr);
}

}  // extern "C"
