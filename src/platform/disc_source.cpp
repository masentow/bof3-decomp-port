#include "platform/disc_source.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

#include <openssl/sha.h>

namespace bof3 {

namespace {

constexpr std::uint32_t kVolumeDescriptorLba = 16;
constexpr std::uint32_t kRootRecordOffset = 156;
constexpr std::uint32_t kLeadIn = 150;  // two seconds of pregap before LBA 0
constexpr std::uint8_t kSync[12] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

std::uint32_t Le32(const std::uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint8_t Bcd(std::uint32_t v) { return static_cast<std::uint8_t>((v / 10) << 4 | (v % 10)); }

// "\BIN\BATTLE\BATTLE.EMI;1" -> "BIN/BATTLE/BATTLE.EMI", upper case.
std::string Normalize(std::string_view path) {
    if (auto semi = path.find(';'); semi != std::string_view::npos) path = path.substr(0, semi);
    std::string out;
    for (char c : path) out += c == '\\' ? '/' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    out.erase(0, out.find_first_not_of('/'));
    return out;
}

bool IsXa(const LayoutFile& f) {
    std::string_view p = f.path;
    return p.size() > 4 && p.substr(p.size() - 4) == ".STR" && f.size % kXaSectorSize == 0;
}

struct FileCloser {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

class CueImage final : public DiscSource {
public:
    CueImage(std::filesystem::path cue, File track) : cue_(std::move(cue)), track_(std::move(track)) {}

    std::optional<DiscFile> Find(std::string_view path) override {
        std::uint8_t raw[kRawSectorSize];
        if (!ReadSector(kVolumeDescriptorLba, raw)) return std::nullopt;
        const std::uint8_t* root = raw + 24 + kRootRecordOffset;
        DiscFile at{Le32(root + 2), Le32(root + 10)};
        std::string rest = Normalize(path);
        while (!rest.empty()) {
            auto slash = rest.find('/');
            std::string part = rest.substr(0, slash);
            rest = slash == std::string::npos ? std::string{} : rest.substr(slash + 1);
            bool found = false;
            for (std::uint32_t off = 0; off < at.size && !found; off += kSectorSize) {
                if (!ReadSector(at.lba + off / kSectorSize, raw)) return std::nullopt;
                const std::uint8_t* dir = raw + 24;
                for (std::uint32_t pos = 0; pos < kSectorSize && dir[pos] != 0; pos += dir[pos]) {
                    const std::uint8_t* rec = dir + pos;
                    if (Normalize({reinterpret_cast<const char*>(rec + 33), rec[32]}) != part) continue;
                    at = {Le32(rec + 2), Le32(rec + 10)};
                    found = true;
                    break;
                }
            }
            if (!found) return std::nullopt;
        }
        return at;
    }

    bool ReadSector(std::uint32_t lba, std::uint8_t* raw) override {
        return std::fseek(track_.get(), static_cast<long>(lba) * kRawSectorSize, SEEK_SET) == 0 &&
               std::fread(raw, 1, kRawSectorSize, track_.get()) == kRawSectorSize;
    }

    std::filesystem::path Cue() const override { return cue_; }
    std::string Describe() const override { return "disc image " + cue_.string(); }

private:
    std::filesystem::path cue_;
    File track_;
};

class ExtractedTree final : public DiscSource {
public:
    ExtractedTree(std::filesystem::path root, std::span<const LayoutFile> layout) : root_(std::move(root)) {
        files_.assign(layout.begin(), layout.end());
        std::sort(files_.begin(), files_.end(), [](const LayoutFile& a, const LayoutFile& b) { return a.lba < b.lba; });
    }

    std::optional<DiscFile> Find(std::string_view path) override {
        std::string want = Normalize(path);
        for (const LayoutFile& f : files_)
            if (want == f.path) return DiscFile{f.lba, IsXa(f) ? f.size / kXaSectorSize * kSectorSize : f.size};
        return std::nullopt;
    }

    bool ReadSector(std::uint32_t lba, std::uint8_t* raw) override {
        auto it = std::upper_bound(files_.begin(), files_.end(), lba,
                                   [](std::uint32_t l, const LayoutFile& f) { return l < f.lba; });
        if (it == files_.begin()) return false;
        const LayoutFile& f = *--it;
        bool xa = IsXa(f);
        std::uint32_t unit = xa ? kXaSectorSize : kSectorSize;
        std::uint64_t offset = static_cast<std::uint64_t>(lba - f.lba) * unit;
        if (offset >= f.size) return false;
        std::uint8_t payload[kXaSectorSize] = {};
        std::ifstream in(root_ / f.path, std::ios::binary);
        if (!in) return false;
        in.seekg(static_cast<std::streamoff>(offset));
        in.read(reinterpret_cast<char*>(payload), unit);
        ComposeSector(lba, {payload, unit}, raw);
        return true;
    }

    std::string Describe() const override { return "extracted disc " + root_.string(); }

private:
    std::filesystem::path root_;
    std::vector<LayoutFile> files_;
};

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

}  // namespace

std::optional<std::vector<std::uint8_t>> DiscSource::ReadFile(std::string_view path) {
    auto file = Find(path);
    if (!file) return std::nullopt;
    std::vector<std::uint8_t> data(file->size);
    std::uint8_t raw[kRawSectorSize];
    for (std::uint32_t off = 0; off < file->size; off += kSectorSize) {
        if (!ReadSector(file->lba + off / kSectorSize, raw)) return std::nullopt;
        std::copy_n(raw + 24, std::min(kSectorSize, file->size - off), data.begin() + off);
    }
    return data;
}

void ComposeSector(std::uint32_t lba, std::span<const std::uint8_t> payload, std::uint8_t* raw) {
    std::memset(raw, 0, kRawSectorSize);
    std::memcpy(raw, kSync, sizeof(kSync));
    std::uint32_t frames = lba + kLeadIn;
    raw[12] = Bcd(frames / (60 * 75));
    raw[13] = Bcd(frames / 75 % 60);
    raw[14] = Bcd(frames % 75);
    raw[15] = 2;  // Mode 2
    if (payload.size() == kXaSectorSize) {
        std::memcpy(raw + 16, payload.data(), kXaSectorSize);
    } else {
        const std::uint8_t subheader[8] = {0, 0, 0x08, 0, 0, 0, 0x08, 0};  // Form 1 data
        std::memcpy(raw + 16, subheader, sizeof(subheader));
        std::memcpy(raw + 24, payload.data(), std::min<std::size_t>(payload.size(), kSectorSize));
    }
}

std::unique_ptr<DiscSource> OpenCueImage(const std::filesystem::path& cue) {
    const auto bin = FirstTrackFile(cue);
    File track(bin ? std::fopen(bin->string().c_str(), "rb") : nullptr);
    if (!track) return nullptr;
    return std::make_unique<CueImage>(cue, std::move(track));
}

std::unique_ptr<DiscSource> OpenExtractedTree(const std::filesystem::path& root, std::span<const LayoutFile> layout) {
    return std::make_unique<ExtractedTree>(root, layout);
}

std::unique_ptr<DiscSource> LocateDisc(std::span<const std::filesystem::path> candidates,
                                       std::span<const LayoutFile> layout) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (const fs::path& c : candidates) {
        if (c.empty()) continue;
        if (fs::is_regular_file(c, ec) && c.extension() == ".cue") {
            if (auto s = OpenCueImage(c)) return s;
            continue;
        }
        if (!fs::is_directory(c, ec)) continue;
        if (fs::exists(c / "SYSTEM.CNF", ec) && fs::exists(c / "SLUS_004.22", ec)) return OpenExtractedTree(c, layout);
        fs::path cue;
        int cues = 0;
        for (const auto& e : fs::directory_iterator(c, ec))
            if (e.path().extension() == ".cue") cue = e.path(), ++cues;
        if (cues == 1)
            if (auto s = OpenCueImage(cue)) return s;
    }
    return nullptr;
}

std::string Sha1Hex(std::span<const std::uint8_t> data) {
    unsigned char digest[SHA_DIGEST_LENGTH];
    SHA1(data.data(), data.size(), digest);
    std::string hex;
    hex.reserve(2 * SHA_DIGEST_LENGTH);
    for (unsigned char b : digest) hex += std::format("{:02x}", b);
    return hex;
}

std::optional<std::string> CheckIdentity(DiscSource& disc, const DiscIdentity& identity) {
    for (const IdentityFile& want : identity.files) {
        const auto data = disc.ReadFile(want.path);
        if (!data) return std::format("{} is missing", want.path);
        if (data->size() != want.size || Sha1Hex(*data) != want.sha1)
            return std::format("{} is not the one on {} ({})", want.path, identity.serial, identity.region);
    }
    return std::nullopt;
}

}  // namespace bof3
