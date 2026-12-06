#include "platform/disc.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <string>

namespace bof3 {

namespace {

constexpr std::uint32_t kRawSectorSize = 2352;
constexpr std::uint32_t kUserDataOffset = 24;  // sync 12 + header 4 + Mode 2 subheader 8
constexpr std::uint32_t kSectorSize = 2048;
constexpr std::uint32_t kVolumeDescriptorLba = 16;
constexpr std::uint32_t kRootRecordOffset = 156;

std::uint32_t Le32(const std::uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// The first FILE line of the sheet: the data track of a PS1 disc.
std::optional<std::filesystem::path> FirstTrackFile(const std::filesystem::path& cue) {
    std::ifstream in(cue);
    std::string line;
    while (std::getline(in, line)) {
        auto start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line.compare(start, 5, "FILE ") != 0) continue;
        auto open = line.find('"', start);
        auto close = open == std::string::npos ? std::string::npos : line.find('"', open + 1);
        if (close == std::string::npos) return std::nullopt;
        return cue.parent_path() / line.substr(open + 1, close - open - 1);
    }
    return std::nullopt;
}

bool SameName(std::string_view record, std::string_view wanted) {
    if (auto semi = record.find(';'); semi != std::string_view::npos) record = record.substr(0, semi);
    return record.size() == wanted.size() &&
           std::equal(record.begin(), record.end(), wanted.begin(),
                      [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) ==
                                                  std::toupper(static_cast<unsigned char>(b)); });
}

}  // namespace

Disc::~Disc() {
    if (track_) std::fclose(track_);
}

bool Disc::Open(const std::filesystem::path& cue) {
    auto bin = FirstTrackFile(cue);
    if (!bin) return false;
    track_ = std::fopen(bin->string().c_str(), "rb");
    return track_ != nullptr;
}

bool Disc::ReadSector(std::uint32_t lba, std::uint8_t* out2048) {
    if (!track_) return false;
    if (std::fseek(track_, static_cast<long>(lba) * kRawSectorSize + kUserDataOffset, SEEK_SET) != 0) return false;
    return std::fread(out2048, 1, kSectorSize, track_) == kSectorSize;
}

std::optional<std::vector<std::uint8_t>> Disc::ReadFile(std::string_view path) {
    std::array<std::uint8_t, kSectorSize> sector{};
    if (!ReadSector(kVolumeDescriptorLba, sector.data())) return std::nullopt;
    const std::uint8_t* root = sector.data() + kRootRecordOffset;
    std::uint32_t dir_lba = Le32(root + 2);
    std::uint32_t dir_size = Le32(root + 10);

    while (!path.empty()) {
        auto slash = path.find('/');
        std::string_view part = path.substr(0, slash);
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
        bool found = false;
        for (std::uint32_t off = 0; off < dir_size && !found; off += kSectorSize) {
            if (!ReadSector(dir_lba + off / kSectorSize, sector.data())) return std::nullopt;
            for (std::uint32_t pos = 0; pos < kSectorSize && sector[pos] != 0; pos += sector[pos]) {
                const std::uint8_t* rec = sector.data() + pos;
                std::string_view name(reinterpret_cast<const char*>(rec + 33), rec[32]);
                if (!SameName(name, part)) continue;
                dir_lba = Le32(rec + 2);
                dir_size = Le32(rec + 10);
                found = true;
                break;
            }
        }
        if (!found) return std::nullopt;
    }

    std::vector<std::uint8_t> data(dir_size);
    for (std::uint32_t off = 0; off < dir_size; off += kSectorSize) {
        if (!ReadSector(dir_lba + off / kSectorSize, sector.data())) return std::nullopt;
        std::copy_n(sector.begin(), std::min(kSectorSize, dir_size - off), data.begin() + off);
    }
    return data;
}

}  // namespace bof3
