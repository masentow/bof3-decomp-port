// The game's disc, from one of the two sources a user can have: a CUE/BIN image, or the
// tree `bof3 disc extract` writes (SYSTEM.CNF, SLUS_004.22, BIN/...). Both serve the same
// two operations the CD layer needs: find a file by its disc path, and read a raw sector
// by LBA, so nothing above this file knows which source is in use.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bof3 {

inline constexpr std::uint32_t kRawSectorSize = 2352;
inline constexpr std::uint32_t kSectorSize = 2048;
inline constexpr std::uint32_t kXaSectorSize = 2336;  // subheader and data of a Mode 2 sector

struct DiscFile {
    std::uint32_t lba;
    std::uint32_t size;
};

// One file of the disc layout, as the decomp's config/disc.toml lists it.
struct LayoutFile {
    const char* path;  // "BIN/BATTLE/BATTLE.EMI"
    std::uint32_t lba;
    std::uint32_t size;  // of the extracted file: an XA stream keeps 2336-byte sectors
};

class DiscSource {
public:
    virtual ~DiscSource() = default;
    // A file by disc path; separators may be '/' or '\', a ";1" version is ignored.
    virtual std::optional<DiscFile> Find(std::string_view path) = 0;
    // The full 2352-byte sector at `lba` (sync, header, subheader, data).
    virtual bool ReadSector(std::uint32_t lba, std::uint8_t* raw) = 0;
    // The CUE sheet when the source is an image (PsyZ reads XA and CD-DA tracks from it).
    virtual std::filesystem::path Cue() const { return {}; }
    virtual std::string Describe() const = 0;

    // A whole file's bytes (the data of each sector).
    std::optional<std::vector<std::uint8_t>> ReadFile(std::string_view path);
};

std::unique_ptr<DiscSource> OpenCueImage(const std::filesystem::path& cue);
std::unique_ptr<DiscSource> OpenExtractedTree(const std::filesystem::path& root, std::span<const LayoutFile> layout);

// The first candidate that holds the game: a .cue file, a folder with SYSTEM.CNF and
// SLUS_004.22 (an extracted tree), or a folder holding one .cue sheet.
std::unique_ptr<DiscSource> LocateDisc(std::span<const std::filesystem::path> candidates,
                                       std::span<const LayoutFile> layout);

// The files and hashes that identify the release the port is built for.
struct IdentityFile {
    const char* path;
    std::uint32_t size;
    const char* sha1;
};
struct DiscIdentity {
    const char* serial;  // "SLUS-00422"
    const char* region;  // "NTSC-U"
    std::span<const IdentityFile> files;
};

// SHA-1 of `data`, as 40 lowercase hex digits.
std::string Sha1Hex(std::span<const std::uint8_t> data);

// Why `disc` is not the release `identity` describes, or nothing when it is.
std::optional<std::string> CheckIdentity(DiscSource& disc, const DiscIdentity& identity);

// Builds the raw sector the drive would return for `lba`, around `payload` (2048 bytes of
// Mode 2 Form 1 data, or 2336 bytes of an XA sector's subheader and data).
void ComposeSector(std::uint32_t lba, std::span<const std::uint8_t> payload, std::uint8_t* raw);

}  // namespace bof3
