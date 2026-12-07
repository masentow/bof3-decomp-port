// Both disc back ends on synthetic discs: an extracted tree (in two spellings) and a CUE/BIN
// image with a minimal ISO 9660 directory, then the identity check.
#include "disc/disc_source.h"

#include "check.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <unistd.h>
#include <vector>

namespace bof3::test {

namespace {

namespace fs = std::filesystem;

constexpr std::uint32_t kCnfLba = 20;
constexpr std::uint32_t kExeLba = 21;
constexpr std::uint32_t kStreamLba = 30;
constexpr std::uint32_t kVolumeDescriptorLba = 16;
constexpr std::uint32_t kRootLba = 18;
constexpr std::size_t kRootRecordOffset = 156;
constexpr std::uint8_t kStreamFill = 0x5A;
const std::string kCnf = "BOOT = cdrom:\\SLUS_004.22;1\n";

fs::path TempFolder(const char* name) {
    const fs::path folder =
        fs::temp_directory_path() / (std::string(name) + "-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder / "BIN");
    return folder;
}

void WriteFile(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> ExeBytes() {
    std::vector<std::uint8_t> data(kSectorSize + 100);
    for (std::size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<std::uint8_t>(i);
    }
    return data;
}

std::vector<std::uint8_t> Bytes(const std::string& text) {
    return {text.begin(), text.end()};
}

// Writes the three files as an extractor would, `upper` or lower case with ";1" versions.
void WriteTree(const fs::path& root, bool upper) {
    const std::vector<std::uint8_t> stream(2 * kXaSectorSize, kStreamFill);
    WriteFile(root / (upper ? "SYSTEM.CNF" : "system.cnf;1"), Bytes(kCnf));
    WriteFile(root / (upper ? "SLUS_004.22" : "slus_004.22;1"), ExeBytes());
    WriteFile(root / "BIN" / (upper ? "A.STR" : "a.str;1"), stream);
}

std::array<LayoutFile, 3> Layout() {
    return {{
        {"SYSTEM.CNF", kCnfLba, static_cast<std::uint32_t>(kCnf.size())},
        {"SLUS_004.22", kExeLba, static_cast<std::uint32_t>(ExeBytes().size())},
        {"BIN/A.STR", kStreamLba, 2 * kXaSectorSize},
    }};
}

void CheckTree(bool upper) {
    const fs::path root = TempFolder(upper ? "bof3-tree-upper" : "bof3-tree-lower");
    WriteTree(root, upper);
    const auto layout = Layout();
    const std::array candidates = {root / "missing", root};
    const auto disc = LocateDisc(candidates, layout);
    CHECK(disc != nullptr);
    if (!disc) {
        return;
    }

    const auto exe = disc->Find("\\slus_004.22;1");
    CHECK(exe && exe->lba == kExeLba && exe->size == ExeBytes().size());
    CHECK(disc->ReadFile("SLUS_004.22") == ExeBytes());
    const auto stream = disc->Find("BIN/A.STR");
    CHECK(stream && stream->size == 2 * kSectorSize);  // as the drive reports a Form 2 file

    std::array<std::uint8_t, kRawSectorSize> raw{};
    CHECK(disc->ReadSector(kStreamLba + 1, raw.data()));
    CHECK(raw[15] == 2 && raw[16] == kStreamFill && raw[16 + kXaSectorSize - 1] == kStreamFill);
    CHECK(raw[12] == 0x00 && raw[13] == 0x02 && raw[14] == 0x31);  // BCD 00:02:31 = LBA 31 + 150
    CHECK(!disc->ReadSector(kStreamLba - 5, raw.data()));
    fs::remove_all(root);
}

// An ISO 9660 directory record for `name` at `lba` with `size` bytes.
std::vector<std::uint8_t> Record(const std::string& name, std::uint32_t lba, std::uint32_t size) {
    constexpr std::size_t kNameOffset = 33;
    std::vector<std::uint8_t> record(kNameOffset + name.size() + (name.size() % 2 == 0 ? 1 : 0));
    record[0] = static_cast<std::uint8_t>(record.size());
    std::memcpy(&record[2], &lba, sizeof(lba));
    std::memcpy(&record[10], &size, sizeof(size));
    record[32] = static_cast<std::uint8_t>(name.size());
    std::memcpy(&record[kNameOffset], name.data(), name.size());
    return record;
}

// A track of raw sectors: the volume descriptor, a root directory and SYSTEM.CNF.
std::vector<std::uint8_t> IsoTrack() {
    const std::uint32_t sectors = kCnfLba + 1;
    std::vector<std::uint8_t> track(static_cast<std::size_t>(sectors) * kRawSectorSize);
    std::vector<std::vector<std::uint8_t>> payloads(sectors,
                                                    std::vector<std::uint8_t>(kSectorSize));

    const auto root = Record(std::string(1, '\0'), kRootLba, kSectorSize);
    std::memcpy(&payloads[kVolumeDescriptorLba][kRootRecordOffset], root.data(), root.size());
    const auto cnf = Record("SYSTEM.CNF;1", kCnfLba, static_cast<std::uint32_t>(kCnf.size()));
    std::memcpy(payloads[kRootLba].data(), cnf.data(), cnf.size());
    std::memcpy(payloads[kCnfLba].data(), kCnf.data(), kCnf.size());

    for (std::uint32_t lba = 0; lba < sectors; ++lba) {
        ComposeSector(lba, payloads[lba], &track[static_cast<std::size_t>(lba) * kRawSectorSize]);
    }
    return track;
}

void CheckCueImage() {
    const fs::path folder = TempFolder("bof3-cue");
    WriteFile(folder / "game.bin", IsoTrack());
    std::ofstream(folder / "game.cue") << "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n";

    const std::array candidates = {folder};
    auto disc = LocateDisc(candidates, Layout());
    CHECK(disc != nullptr && disc->Cue() == folder / "game.cue");
    if (!disc) {
        return;
    }
    CHECK(disc->ReadFile("system.cnf") == Bytes(kCnf));
    CHECK(!disc->Find("BIN/A.STR"));
    disc.reset();
    fs::remove_all(folder);
}

void CheckIdentityOfTree() {
    const fs::path root = TempFolder("bof3-identity");
    WriteTree(root, true);
    const auto disc = OpenExtractedTree(root, Layout());
    const auto size = static_cast<std::uint32_t>(kCnf.size());
    const std::string sha = Sha1Hex(Bytes(kCnf));

    const std::array right = {IdentityFile{"SYSTEM.CNF", size, sha.c_str()}};
    CHECK(!CheckIdentity(*disc, {"SLUS-00422", "NTSC-U", right}));
    const std::array wrong = {
        IdentityFile{"SYSTEM.CNF", size, "0000000000000000000000000000000000000000"}};
    CHECK(CheckIdentity(*disc, {"SLUS-00422", "NTSC-U", wrong}).has_value());
    CHECK(Sha1Hex({}) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    fs::remove_all(root);
}

void CheckOverrides() {
    const fs::path root = TempFolder("bof3-ov-base");
    const fs::path high = TempFolder("bof3-ov-high");
    const fs::path low = TempFolder("bof3-ov-low");
    WriteTree(root, true);

    const std::string localized = "BOOT = cdrom:\\LOCALIZED\n";
    WriteFile(high / "system.cnf", Bytes(localized));
    WriteFile(low / "SYSTEM.CNF", Bytes("lower priority"));

    const auto layout = Layout();
    const std::array roots = {high, low, root / "absent"};
    auto disc = WrapWithOverrides(OpenExtractedTree(root, layout), roots, layout);
    CHECK(disc != nullptr);
    if (!disc) {
        return;
    }
    CHECK(disc->ReadFile("SYSTEM.CNF") == Bytes(localized));
    CHECK(disc->ReadFile("SLUS_004.22") == ExeBytes());  // untouched files fall through
    CHECK(disc->Describe().find("overrides:") != std::string::npos);

    disc.reset();
    fs::remove_all(root);
    fs::remove_all(high);
    fs::remove_all(low);
}

}  // namespace

void TestDiscSources() {
    CheckTree(true);
    CheckTree(false);
    CheckCueImage();
    CheckIdentityOfTree();
    CheckOverrides();
}

}  // namespace bof3::test
