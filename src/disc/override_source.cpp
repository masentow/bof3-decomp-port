// Disc file overrides for localization and asset mods: replaces matching disc files from one
// or more folders while passing everything else through to the verified base disc.
#include "disc/disc_source.h"

#include "disc_path.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace bof3 {

namespace {

bool IsXa(const LayoutFile& file) {
    const std::string_view path = file.path;
    return path.ends_with(".STR") && file.size % kXaSectorSize == 0;
}

std::map<std::string, std::filesystem::path> IndexOverrides(
    std::span<const std::filesystem::path> roots, std::vector<std::filesystem::path>& active) {
    std::map<std::string, std::filesystem::path> index;
    std::error_code ec;
    for (const auto& root : roots) {
        if (root.empty() || !std::filesystem::is_directory(root, ec)) {
            continue;
        }
        bool used = false;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const std::string relative = entry.path().lexically_relative(root).generic_string();
            const std::string key = disc::NormalizePath(relative);
            if (index.emplace(key, entry.path()).second) {
                used = true;
            }
        }
        if (used) {
            active.push_back(root);
        }
    }
    return index;
}

bool ReadOverrideBytes(const std::filesystem::path& path, std::uint64_t offset,
                       std::span<std::uint8_t> out) {
    std::ifstream in(path, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(offset));
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(in) || in.eof();
}

class OverrideSource final : public DiscSource {
public:
    OverrideSource(std::unique_ptr<DiscSource> base,
                   std::map<std::string, std::filesystem::path> overrides,
                   std::vector<std::filesystem::path> active_roots,
                   std::span<const LayoutFile> layout)
        : base_(std::move(base)),
          overrides_(std::move(overrides)),
          active_roots_(std::move(active_roots)),
          files_(layout.begin(), layout.end()) {
        std::ranges::sort(files_, {}, &LayoutFile::lba);
    }

    std::optional<DiscFile> Find(std::string_view path) override {
        auto found = base_->Find(path);
        if (!found) {
            return found;
        }
        const auto over = overrides_.find(disc::NormalizePath(path));
        if (over == overrides_.end()) {
            return found;
        }
        std::error_code ec;
        const std::uintmax_t size = std::filesystem::file_size(over->second, ec);
        if (!ec && !over->first.ends_with(".STR") && size <= found->size) {
            found->size = static_cast<std::uint32_t>(size);
        }
        return found;
    }

    bool ReadSector(std::uint32_t lba, std::uint8_t* raw) override {
        const auto next = std::ranges::upper_bound(files_, lba, {}, &LayoutFile::lba);
        if (next == files_.begin()) {
            return base_->ReadSector(lba, raw);
        }

        const LayoutFile& file = *std::prev(next);
        const auto over = overrides_.find(file.path);
        if (over == overrides_.end()) {
            return base_->ReadSector(lba, raw);
        }

        const std::uint32_t unit = IsXa(file) ? kXaSectorSize : kSectorSize;
        const std::uint64_t offset = static_cast<std::uint64_t>(lba - file.lba) * unit;
        if (offset >= file.size) {
            return base_->ReadSector(lba, raw);
        }

        std::array<std::uint8_t, kXaSectorSize> payload{};
        if (!ReadOverrideBytes(over->second, offset, std::span(payload).first(unit))) {
            return false;
        }
        ComposeSector(lba, std::span(payload).first(unit), raw);
        return true;
    }

    [[nodiscard]] std::filesystem::path Cue() const override { return base_->Cue(); }

    [[nodiscard]] std::string Describe() const override {
        std::string out = base_->Describe() + " + overrides:";
        for (const auto& root : active_roots_) {
            out += ' ';
            out += root.string();
        }
        return out;
    }

private:
    std::unique_ptr<DiscSource> base_;
    std::map<std::string, std::filesystem::path> overrides_;
    std::vector<std::filesystem::path> active_roots_;
    std::vector<LayoutFile> files_;
};

}  // namespace

std::unique_ptr<DiscSource> WrapWithOverrides(std::unique_ptr<DiscSource> base,
                                              std::span<const std::filesystem::path> roots,
                                              std::span<const LayoutFile> layout) {
    if (!base || roots.empty()) {
        return base;
    }
    std::vector<std::filesystem::path> active;
    auto overrides = IndexOverrides(roots, active);
    if (overrides.empty()) {
        return base;
    }
    return std::make_unique<OverrideSource>(std::move(base), std::move(overrides),
                                            std::move(active), layout);
}

}  // namespace bof3
