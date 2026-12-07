// Program images in RAM: which are installed, their thunks, and which pages may run.
#include "core/overlay_registry.h"

#include "core/address_space.h"
#include "core/call_hooks.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>
#include <vector>

namespace bof3 {

namespace {

constexpr std::uint32_t kPageSize = 0x1000U;
constexpr std::uint32_t kFnvOffsetBasis = 0x811C9DC5U;
constexpr std::uint32_t kFnvPrime = 0x01000193U;

std::uint32_t Fnv1a(const std::uint8_t* bytes, std::uint32_t size) {
    std::uint32_t hash = kFnvOffsetBasis;
    for (std::uint32_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * kFnvPrime;
    }
    return hash;
}

const void* Body(const ImageFunction& f) {
    return f.HasBody() ? f.native : nullptr;
}

bool RetailBytesInRam(const ImageFunction& f) {
    return InRam(f.address) && InRam(f.address + f.size - 1) &&
           Fnv1a(HostPointer(f.address), f.size) == f.hash;
}

bool CodeInRam(const ProgramImage& image) {
    return std::ranges::all_of(image.functions, RetailBytesInRam);
}

bool HooksIntact(const ProgramImage& image) {
    return std::ranges::all_of(image.functions, [](const ImageFunction& f) {
        return HookIntact(f.address, f.size, Body(f));
    });
}

// Every page any of the image's functions touches, once each.
std::vector<std::uint32_t> CodePages(const ProgramImage& image) {
    std::vector<std::uint32_t> pages;
    for (const ImageFunction& f : image.functions) {
        for (std::uint32_t page = f.address & ~(kPageSize - 1); page < f.address + f.size;
             page += kPageSize) {
            pages.push_back(page);
        }
    }

    std::ranges::sort(pages);
    const auto duplicates = std::ranges::unique(pages);
    pages.erase(duplicates.begin(), duplicates.end());
    return pages;
}

}  // namespace

OverlayRegistry::OverlayRegistry(std::span<const ProgramImage> images,
                                 SetExecutableFn set_executable)
    : images_(images), set_executable_(set_executable) {
    for (const ProgramImage& image : images_) {
        for (const ImageFunction& f : image.functions) {
            by_address_.emplace_back(&f, &image);
        }
    }
    std::ranges::sort(by_address_, {}, [](const auto& entry) { return entry.first->address; });
}

std::size_t OverlayRegistry::Refresh() {
    for (const ProgramImage* image : std::vector(installed_)) {
        if (!HooksIntact(*image)) {
            Forget(*image);
        }
    }

    std::size_t installed = 0;
    for (const ProgramImage& image : images_) {
        if (image.functions.empty() || IsInstalled(image)) {
            continue;
        }
        if (!RetailBytesInRam(image.functions.front()) || !CodeInRam(image)) {
            continue;
        }
        Install(image);
        ++installed;
    }
    return installed;
}

const ImageFunction* OverlayRegistry::FunctionAt(std::uint32_t address) const {
    const auto [first, last] = std::ranges::equal_range(
        by_address_, address, {}, [](const auto& entry) { return entry.first->address; });
    for (const auto& [function, image] : std::ranges::subrange(first, last)) {
        if (IsInstalled(*image)) {
            return function;
        }
    }
    return first == last ? nullptr : first->first;
}

const ImageFunction* OverlayRegistry::InstalledFunctionCovering(std::uint32_t address,
                                                                const ProgramImage** image) const {
    for (const ProgramImage* candidate : installed_) {
        for (const ImageFunction& f : candidate->functions) {
            if (address - f.address < f.size) {
                if (image) {
                    *image = candidate;
                }
                return &f;
            }
        }
    }
    return nullptr;
}

bool OverlayRegistry::IsInstalled(const ProgramImage& image) const {
    return std::ranges::find(installed_, &image) != installed_.end();
}

std::vector<const ImageFunction*> OverlayRegistry::MissingBodies() const {
    std::vector<const ImageFunction*> missing;
    for (const auto& [function, image] : by_address_) {
        if (!function->HasBody()) {
            missing.push_back(function);
        }
    }
    return missing;
}

void OverlayRegistry::Install(const ProgramImage& image) {
    for (const ImageFunction& f : image.functions) {
        WriteHook(f.address, f.size, Body(f));
    }
    installed_.push_back(&image);
    CountExecutablePages(image, +1);
}

// Writes nothing: the game is loading other code over the image.
void OverlayRegistry::Forget(const ProgramImage& image) {
    std::erase(installed_, &image);
    CountExecutablePages(image, -1);
}

void OverlayRegistry::CountExecutablePages(const ProgramImage& image, int delta) {
    for (std::uint32_t page : CodePages(image)) {
        int& users = executable_pages_[page];
        const bool was_executable = users > 0;
        users += delta;
        if (was_executable != (users > 0)) {
            set_executable_(page, kPageSize, users > 0);
        }
    }
}

}  // namespace bof3
