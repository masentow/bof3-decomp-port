// Human-editable JSON keybindings parser and serializer (no external JSON dependency).
#include "core/keybindings.h"

#include <array>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace bof3 {

namespace {

constexpr std::array<std::string_view, kPadButtonCount> kButtonNames = {
    "l2",     "r2", "l1", "r1",    "triangle", "circle", "cross", "square",
    "select", "l3", "r3", "start", "up",       "right",  "down",  "left",
};

constexpr std::array<PadButton, kPadButtonCount> kDisplayOrder = {
    PadButton::Up,    PadButton::Down,   PadButton::Left,   PadButton::Right,
    PadButton::Cross, PadButton::Circle, PadButton::Square, PadButton::Triangle,
    PadButton::L1,    PadButton::R1,     PadButton::L2,     PadButton::R2,
    PadButton::L3,    PadButton::R3,     PadButton::Start,  PadButton::Select,
};

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != b[i]) {
            return false;
        }
    }
    return true;
}

std::size_t FindButtonIndex(std::string_view name) {
    for (std::size_t i = 0; i < kButtonNames.size(); ++i) {
        if (EqualsIgnoreCase(name, kButtonNames[i])) {
            return i;
        }
    }
    return kPadButtonCount;
}

struct JsonCursor {
    std::string_view src;
    std::size_t pos = 0;
    std::string error{};

    void SkipWs() {
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) {
            ++pos;
        }
    }

    bool Consume(char expected) {
        SkipWs();
        if (pos >= src.size() || src[pos] != expected) {
            error = std::string("expected '") + expected + "'";
            return false;
        }
        ++pos;
        return true;
    }

    bool Peek(char ch) {
        SkipWs();
        return pos < src.size() && src[pos] == ch;
    }

    bool ParseString(std::string& out) {
        if (!Consume('"')) {
            return false;
        }
        out.clear();
        while (pos < src.size()) {
            const char ch = src[pos++];
            if (ch == '"') {
                return true;
            }
            if (ch != '\\') {
                out.push_back(ch);
                continue;
            }
            if (pos >= src.size()) {
                error = "unterminated escape in string";
                return false;
            }
            const char esc = src[pos++];
            out.push_back(esc == 'n' ? '\n' : esc);
            if (esc == 't') {
                out.back() = '\t';
            }
        }
        error = "unterminated string";
        return false;
    }

    template <typename Fn>
    bool ParseList(char open, char close, Fn&& on_item) {
        if (!Consume(open)) {
            return false;
        }
        if (Peek(close)) {
            ++pos;
            return true;
        }
        while (true) {
            if (!on_item()) {
                return false;
            }
            if (Peek(',')) {
                ++pos;
                continue;
            }
            return Consume(close);
        }
    }

    template <typename Fn>
    bool ParseObject(Fn&& on_entry) {
        return ParseList('{', '}', [&]() {
            std::string key;
            return ParseString(key) && Consume(':') && on_entry(key);
        });
    }

    bool SkipValue();
};

bool JsonCursor::SkipValue() {
    SkipWs();
    if (pos >= src.size()) {
        error = "unexpected end of JSON";
        return false;
    }
    const char ch = src[pos];
    if (ch == '"') {
        std::string ignored;
        return ParseString(ignored);
    }
    if (ch == '{') {
        return ParseObject([this](std::string_view) { return SkipValue(); });
    }
    if (ch == '[') {
        return ParseList('[', ']', [this]() { return SkipValue(); });
    }
    while (pos < src.size() && src[pos] != ',' && src[pos] != '}' && src[pos] != ']' &&
           !std::isspace(static_cast<unsigned char>(src[pos]))) {
        ++pos;
    }
    return true;
}

bool ParseKeyList(JsonCursor& cur, std::vector<std::string>& out) {
    out.clear();
    auto push_key = [&]() {
        std::string key;
        if (!cur.ParseString(key)) {
            return false;
        }
        if (!key.empty()) {
            out.push_back(std::move(key));
        }
        return true;
    };
    if (cur.Peek('"')) {
        return push_key();
    }
    if (!cur.Peek('[')) {
        cur.error = "binding must be a key string or array of key strings";
        return false;
    }
    return cur.ParseList('[', ']', push_key);
}

void WriteQuoted(std::ostringstream& out, std::string_view text) {
    out << '"';
    for (const char ch : text) {
        if (ch == '"' || ch == '\\') {
            out << '\\';
        }
        out << ch;
    }
    out << '"';
}

void WriteKeyValue(std::ostringstream& out, const std::vector<std::string>& keys) {
    if (keys.size() == 1) {
        WriteQuoted(out, keys[0]);
        return;
    }
    out << '[';
    for (std::size_t k = 0; k < keys.size(); ++k) {
        if (k > 0) {
            out << ", ";
        }
        WriteQuoted(out, keys[k]);
    }
    out << ']';
}

}  // namespace

Keybindings DefaultKeybindings() {
    Keybindings out;
    constexpr std::array<std::string_view, kPadButtonCount> kDefaults = {
        "W",         "E", "Q", "R",      "S",  "D",     "X",    "Z",
        "Backspace", "1", "2", "Return", "Up", "Right", "Down", "Left",
    };
    for (std::size_t i = 0; i < kPadButtonCount; ++i) {
        out.keys[i] = {std::string(kDefaults[i])};
    }
    return out;
}

std::string_view PadButtonName(PadButton button) {
    const auto idx = static_cast<std::size_t>(button);
    return idx < kButtonNames.size() ? kButtonNames[idx] : std::string_view{};
}

bool ParseKeybindingsJson(std::string_view json, Keybindings& out, std::string& error) {
    out = DefaultKeybindings();
    JsonCursor cur{json};
    auto apply = [&](std::string_view key) {
        const std::size_t idx = FindButtonIndex(key);
        return idx < kPadButtonCount ? ParseKeyList(cur, out.keys[idx]) : cur.SkipValue();
    };
    if (!cur.ParseObject([&](std::string_view key) {
            return key == "bindings" ? cur.ParseObject(apply) : apply(key);
        })) {
        error = cur.error;
        return false;
    }
    cur.SkipWs();
    if (cur.pos != cur.src.size()) {
        error = "trailing characters after JSON object";
        return false;
    }
    return true;
}

std::string FormatKeybindingsJson(const Keybindings& bindings) {
    std::ostringstream out;
    out << "{\n"
        << "  \"note\": \"Edit keys with SDL key names (e.g. \\\"Up\\\", \\\"Return\\\", "
           "\\\"Space\\\", \\\"Z\\\", \\\"Left Shift\\\") or arrays of keys. Changes reload "
           "automatically while the game is running.\",\n"
        << "  \"bindings\": {\n";
    for (std::size_t i = 0; i < kDisplayOrder.size(); ++i) {
        const PadButton button = kDisplayOrder[i];
        out << "    ";
        WriteQuoted(out, PadButtonName(button));
        out << ": ";
        WriteKeyValue(out, bindings.keys[static_cast<std::size_t>(button)]);
        out << (i + 1 < kDisplayOrder.size() ? ",\n" : "\n");
    }
    out << "  }\n}\n";
    return out.str();
}

bool WriteDefaultKeybindingsIfMissing(const std::filesystem::path& file) {
    if (file.empty()) {
        return false;
    }
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        return true;
    }
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    std::ofstream out(file);
    out << FormatKeybindingsJson(DefaultKeybindings());
    return static_cast<bool>(out);
}

bool LoadKeybindingsFile(const std::filesystem::path& file, Keybindings& out, std::string& error) {
    std::ifstream in(file);
    if (!in) {
        error = "cannot open file";
        return false;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    return ParseKeybindingsJson(buf.str(), out, error);
}

}  // namespace bof3
