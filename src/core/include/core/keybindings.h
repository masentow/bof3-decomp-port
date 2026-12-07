// PlayStation controller keybindings stored as a human-editable JSON file.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace bof3 {

// Order matches the 16 digital PS1 pad bits (bit i = 1 << i in PsyZ / libetc PadRead).
enum class PadButton : std::size_t {
    L2 = 0,
    R2 = 1,
    L1 = 2,
    R1 = 3,
    Triangle = 4,
    Circle = 5,
    Cross = 6,
    Square = 7,
    Select = 8,
    L3 = 9,
    R3 = 10,
    Start = 11,
    Up = 12,
    Right = 13,
    Down = 14,
    Left = 15,
    Count = 16,
};

constexpr std::size_t kPadButtonCount = static_cast<std::size_t>(PadButton::Count);

struct Keybindings {
    std::array<std::vector<std::string>, kPadButtonCount> keys;
};

// The default keyboard layout (matching PsyZ's stock bindings).
Keybindings DefaultKeybindings();

// JSON key name for a PlayStation button (e.g. "cross", "up", "start").
std::string_view PadButtonName(PadButton button);

// Parses `json` into `out` (starting from defaults for any omitted buttons). Returns false and
// writes a brief diagnostic to `error` on malformed JSON or wrong value types.
bool ParseKeybindingsJson(std::string_view json, Keybindings& out, std::string& error);

// Formats `bindings` as indented, human-editable JSON.
std::string FormatKeybindingsJson(const Keybindings& bindings);

// Writes `DefaultKeybindings()` to `file` when `file` does not exist yet.
bool WriteDefaultKeybindingsIfMissing(const std::filesystem::path& file);

// Reads and parses `file`; returns false with `error` if unreadable or invalid.
bool LoadKeybindingsFile(const std::filesystem::path& file, Keybindings& out, std::string& error);

}  // namespace bof3
