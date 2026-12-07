// CD-ROM MDEC stream feeder for PsyZ's StSetRing / StGetNext ring buffer (used by LOGO.EXE).
// PsyZ plays real-time XA audio on CdRead2(CdlModeRT) and provides DecDCTvlc/MDEC decoding,
// while leaving StCdInterrupt unimplemented; this feeds interleaved video sectors into StRing.
#include "disc/disc_source.h"
#include "sdk/cd.h"

#include <cstdint>
#include <cstring>

extern "C" {
#include "libcd_stream.h"
int psyz_CdRead2(long mode);
u_long psyz_StGetNext(u_long** addr, u_long** header);
int CdControl(u_char com, u_char* param, u_char* result);
}

namespace {

constexpr std::uint32_t kLeadIn = 150;
constexpr std::size_t kSubmodeOffset = 18;
constexpr std::size_t kDataOffset = 24;
constexpr std::size_t kStrHeaderSize = 32;
constexpr std::size_t kStrChunkSize = 2016;  // 504 u32 words (0x3F * sizeof(StHEADER))
constexpr std::uint8_t kSubmodeAudio = 0x04;
constexpr std::uint16_t kStrMagicId = 0x0160;
constexpr std::uint16_t kStrVideoType = 0x8001;
constexpr int kMaxSectorsPerPump = 64;

struct StreamState {
    bool active = false;
    std::uint32_t lba = 0;
    std::int32_t frame_base = -1;
    std::uint32_t frame_no = 0;
    std::uint16_t frame_expected = 0;
    std::uint16_t frame_received = 0;
};

StreamState g_stream;

std::uint32_t FromBcd(std::uint8_t bcd) {
    return static_cast<std::uint32_t>((bcd >> 4) * 10 + (bcd & 0x0F));
}

std::uint32_t CurrentCdLba() {
    u_char loc[8] = {};
    CdControl(CdlGetlocL, nullptr, loc);
    const std::uint32_t frames = (FromBcd(loc[0]) * 60U + FromBcd(loc[1])) * 75U + FromBcd(loc[2]);
    return frames >= kLeadIn ? frames - kLeadIn : 0U;
}

bool BeginFrame(const StHEADER& hdr) {
    if (StRingSize <= 0 || hdr.nSectors == 0 || hdr.nSectors >= StRingSize) {
        return false;
    }
    if (StRingIdx1 + hdr.nSectors >= StRingSize) {
        if (StRingAddr[StRingIdx1].id != 0) {
            return false;
        }
        StRingAddr[StRingIdx1].id = 1;  // wrap marker for StGetNext
        StRingIdx1 = 0;
    }
    if (StRingAddr[StRingIdx1].id != 0) {
        return false;
    }
    StRingAddr[StRingIdx1] = hdr;
    StRingAddr[StRingIdx1].id = 0;  // unpublished until every sector of the frame arrives
    g_stream.frame_base = StRingIdx1;
    g_stream.frame_no = hdr.frameCount;
    g_stream.frame_expected = hdr.nSectors;
    g_stream.frame_received = 0;
    return true;
}

bool IngestVideoSector(const std::uint8_t* raw) {
    StHEADER hdr{};
    std::memcpy(&hdr, raw + kDataOffset, sizeof(hdr));
    if (hdr.id != kStrMagicId || hdr.type != kStrVideoType) {
        return false;
    }
    if (hdr.secCount == 0 && !BeginFrame(hdr)) {
        return false;
    }
    if (g_stream.frame_base < 0 || hdr.frameCount != g_stream.frame_no ||
        hdr.secCount >= g_stream.frame_expected) {
        return false;
    }

    auto* data_base = reinterpret_cast<std::uint8_t*>(&StRingAddr[StRingSize]);
    const std::size_t slot = static_cast<std::size_t>(g_stream.frame_base + hdr.secCount);
    std::memcpy(data_base + slot * kStrChunkSize, raw + kDataOffset + kStrHeaderSize,
                kStrChunkSize);
    ++g_stream.frame_received;
    if (g_stream.frame_received == g_stream.frame_expected) {
        StRingAddr[g_stream.frame_base].id = 2;  // ready for StGetNext
        StRingIdx1 = g_stream.frame_base + g_stream.frame_expected;
        g_stream.frame_base = -1;
        return true;
    }
    return false;
}

}  // namespace

extern "C" {

int CdRead2(long mode) {
    g_stream = StreamState{};
    if (mode & CdlModeStream) {
        g_stream.lba = CurrentCdLba();
        g_stream.active = true;
    }
    return psyz_CdRead2(mode);
}

void StCdInterrupt(void) {
    if (!g_stream.active || !StRingAddr || StRingSize <= 0) {
        return;
    }
    std::uint8_t raw[bof3::kRawSectorSize];
    if (!bof3::ReadDiscSector(g_stream.lba, raw)) {
        g_stream.active = false;
        return;
    }
    ++g_stream.lba;
    if ((raw[kSubmodeOffset] & kSubmodeAudio) == 0) {
        IngestVideoSector(raw);
    }
}

u_long StGetNext(u_long** addr, u_long** header) {
    if (psyz_StGetNext(addr, header) == 0) {
        return 0;
    }
    if (!g_stream.active || !StRingAddr || StRingSize <= 0) {
        return 1;
    }
    for (int i = 0; i < kMaxSectorsPerPump && g_stream.active; ++i) {
        StCdInterrupt();
        if (psyz_StGetNext(addr, header) == 0) {
            return 0;
        }
    }
    return 1;
}

}  // extern "C"
