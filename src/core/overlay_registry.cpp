#include "core/overlay_registry.h"

#include <algorithm>
#include <ranges>

#include "core/address_space.h"
#include "core/call_hooks.h"

namespace bof3 {

namespace {

constexpr std::uint32_t kPageSize = 0x1000u;

std::uint32_t Fnv1a(const std::uint8_t* p, std::uint32_t n) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint32_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

const void* Body(const ImageFunction& f) { return f.HasBody() ? f.native : nullptr; }

bool RetailBytesInRam(const ImageFunction& f) {
    return InRam(f.address) && InRam(f.address + f.size - 1) && Fnv1a(HostPointer(f.address), f.size) == f.hash;
}

}  // namespace

OverlayRegistry::OverlayRegistry(std::span<const ProgramImage> images, SetExecutableFn set_executable)
    : images_(images), set_executable_(set_executable) {
    for (const ProgramImage& image : images_)
        for (const ImageFunction& f : image.functions) by_address_.emplace_back(&f, &image);
    std::ranges::sort(by_address_, {}, [](const auto& entry) { return entry.first->address; });
}

std::size_t OverlayRegistry::Refresh() {
    for (const ProgramImage* image : std::vector(installed_))
        if (!HooksIntact(*image)) Forget(*image);

    std::size_t installed = 0;
    for (const ProgramImage& image : images_) {
        if (image.functions.empty() || IsInstalled(image)) continue;
        if (!RetailBytesInRam(image.functions.front()) || !CodeInRam(image)) continue;
        Install(image);
        ++installed;
    }
    return installed;
}

const ImageFunction* OverlayRegistry::FunctionAt(std::uint32_t address) const {
    const auto [first, last] =
        std::ranges::equal_range(by_address_, address, {}, [](const auto& entry) { return entry.first->address; });
    for (const auto& [function, image] : std::ranges::subrange(first, last))
        if (IsInstalled(*image)) return function;
    return first == last ? nullptr : first->first;
}

const ImageFunction* OverlayRegistry::InstalledFunctionCovering(std::uint32_t address,
                                                                const ProgramImage** image) const {
    for (const ProgramImage* candidate : installed_)
        for (const ImageFunction& f : candidate->functions)
            if (address - f.address < f.size) {
                if (image) *image = candidate;
                return &f;
            }
    return nullptr;
}

bool OverlayRegistry::IsInstalled(const ProgramImage& image) const {
    return std::ranges::find(installed_, &image) != installed_.end();
}

std::vector<const ImageFunction*> OverlayRegistry::MissingBodies() const {
    std::vector<const ImageFunction*> missing;
    for (const auto& [function, image] : by_address_)
        if (!function->HasBody()) missing.push_back(function);
    return missing;
}

bool OverlayRegistry::CodeInRam(const ProgramImage& image) const {
    return std::ranges::all_of(image.functions, RetailBytesInRam);
}

bool OverlayRegistry::HooksIntact(const ProgramImage& image) const {
    return std::ranges::all_of(image.functions,
                               [](const ImageFunction& f) { return HookIntact(f.address, f.size, Body(f)); });
}

void OverlayRegistry::Install(const ProgramImage& image) {
    for (const ImageFunction& f : image.functions) WriteHook(f.address, f.size, Body(f));
    installed_.push_back(&image);
    CountExecutablePages(image, +1);
}

// Writes nothing: the game is loading other code over the image.
void OverlayRegistry::Forget(const ProgramImage& image) {
    std::erase(installed_, &image);
    CountExecutablePages(image, -1);
}

void OverlayRegistry::CountExecutablePages(const ProgramImage& image, int delta) {
    std::vector<std::uint32_t> pages;
    for (const ImageFunction& f : image.functions)
        for (std::uint32_t page = f.address & ~(kPageSize - 1); page < f.address + f.size; page += kPageSize)
            pages.push_back(page);
    std::ranges::sort(pages);
    const auto unique = std::ranges::unique(pages);
    for (std::uint32_t page : std::ranges::subrange(pages.begin(), unique.begin())) {
        int& users = executable_pages_[page];
        const bool was_executable = users > 0;
        users += delta;
        if (was_executable != (users > 0)) set_executable_(page, kPageSize, users > 0);
    }
}

}  // namespace bof3
