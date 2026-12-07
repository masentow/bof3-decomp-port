// Which native module backs which program image in RAM.
//
// The game loads its program images itself: the executable at boot, then EMI entries into
// shared overlay windows. Their data stays as loaded (tables, strings, retail pointers);
// their code bytes are dead. When every function of an image is in RAM with the build's
// retail bytes (size and FNV-1a hash), Refresh installs the image: each function's entry
// becomes a jump to its native body (call_hooks) and its pages executable. When the game
// loads other code over it, Refresh forgets it. Nothing original ever runs: a call into a
// window with no installed image faults on non-executable memory instead.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bof3 {

struct ImageFunction {
    std::uint32_t address;  // PS1 entry address
    std::uint32_t size;  // bytes of MIPS code in the retail image
    std::uint32_t hash;  // FNV-1a of those bytes
    const char* name;
    const void* native;  // the native body, or `address` itself when its unit did not build

    [[nodiscard]] bool HasBody() const {
        return reinterpret_cast<std::uintptr_t>(native) != address;
    }
};

struct ProgramImage {
    const char* name;  // "exe/slus_004_22", "emi/scenario/scena16/00"
    std::span<const ImageFunction> functions;  // sorted by address
};

class OverlayRegistry {
public:
    // Lets the CPU run (or stops it running) the pages that hold [address, address + size).
    using SetExecutableFn = bool (*)(std::uint32_t address, std::uint32_t size, bool executable);

    OverlayRegistry(std::span<const ProgramImage> images, SetExecutableFn set_executable);

    // Forgets installed images whose code the game has overwritten, then installs every image
    // whose retail code is complete in RAM. Returns how many it installed.
    std::size_t Refresh();

    // The function whose entry is `address`, from an installed image if one holds it.
    [[nodiscard]] const ImageFunction* FunctionAt(std::uint32_t address) const;

    // The installed function whose bytes cover `address`, and its image.
    const ImageFunction* InstalledFunctionCovering(std::uint32_t address,
                                                   const ProgramImage** image) const;

    // Whether Refresh installed `image` and the game has not overwritten it since.
    [[nodiscard]] bool IsInstalled(const ProgramImage& image) const;

    // The images installed now, in install order.
    [[nodiscard]] std::span<const ProgramImage* const> Installed() const { return installed_; }

    // Every function of every image whose unit did not build.
    [[nodiscard]] std::vector<const ImageFunction*> MissingBodies() const;

private:
    void Install(const ProgramImage& image);
    void Forget(const ProgramImage& image);
    void CountExecutablePages(const ProgramImage& image, int delta);

    std::span<const ProgramImage> images_;
    SetExecutableFn set_executable_;
    std::vector<const ProgramImage*> installed_;
    std::vector<std::pair<const ImageFunction*, const ProgramImage*>> by_address_;
    std::unordered_map<std::uint32_t, int> executable_pages_;  // page -> installed images using it
};

}  // namespace bof3
