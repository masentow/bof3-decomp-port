// The user's own disc image (CUE + BIN): enough ISO 9660 to read a file by path before
// the game starts. Everything the game reads at run time goes through PsyZ's CD layer.
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace bof3 {

class Disc {
public:
    Disc() = default;
    Disc(const Disc&) = delete;
    Disc& operator=(const Disc&) = delete;
    ~Disc();

    // Opens the data track of a CUE sheet. False when the sheet or its first BIN is unusable.
    bool Open(const std::filesystem::path& cue);

    // The bytes of the file at an ISO 9660 path such as "SLUS_004.22", or nothing.
    std::optional<std::vector<std::uint8_t>> ReadFile(std::string_view path);

private:
    bool ReadSector(std::uint32_t lba, std::uint8_t* out2048);

    std::FILE* track_ = nullptr;
};

}  // namespace bof3
