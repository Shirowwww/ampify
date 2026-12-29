#include "shortcut.hpp"

#include <array>
#include <cctype>
#include <utility>
#include <vector>

#include "i18n.hpp"
#include "text_util.hpp"

namespace ampify {

namespace {

struct NamedKey {
    std::string_view name;
    unsigned code;
};

constexpr NamedKey kNamedKeys[] = {
    {"Left", 0x25},      {"Right", 0x27},     {"Up", 0x26},       {"Down", 0x28},           {"Space", 0x20},
    {"Enter", 0x0D},     {"Escape", 0x1B},    {"Tab", 0x09},      {"Backspace", 0x08},      {"Delete", 0x2E},
    {"Home", 0x24},      {"End", 0x23},       {"PageUp", 0x21},   {"PageDown", 0x22},       {"MediaPlayPause", 0xB3},
    {"MediaNextTrack", 0xB0},                 {"MediaPreviousTrack", 0xB1},                 {"MediaStop", 0xB2},
};
constexpr unsigned kF1 = 0x70;
constexpr unsigned kFunctionKeys = 24;
constexpr unsigned kFirstMediaKey = 0xB0;
constexpr unsigned kLastMediaKey = 0xB3;

struct ModifierName {
    std::string_view written;  // in lower case
    bool ShortcutKeys::*field;
};
constexpr ModifierName kModifiers[] = {{"ctrl", &ShortcutKeys::ctrl}, {"control", &ShortcutKeys::ctrl},
                                       {"alt", &ShortcutKeys::alt},   {"shift", &ShortcutKeys::shift},
                                       {"win", &ShortcutKeys::win},   {"meta", &ShortcutKeys::win}};
// In the order they are written.
constexpr std::array<std::pair<std::string_view, bool ShortcutKeys::*>, 4> kWritten = {{
    {"Ctrl", &ShortcutKeys::ctrl}, {"Alt", &ShortcutKeys::alt}, {"Shift", &ShortcutKeys::shift}, {"Win", &ShortcutKeys::win}}};

bool IsLetterOrDigit(unsigned code) { return (code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9'); }

// The code of "f1" to "f24", 0 for anything else.
unsigned FunctionKey(std::string_view lower) {
    if (lower.size() < 2 || lower.size() > 3 || lower[0] != 'f' || lower[1] == '0') return 0;
    unsigned number = 0;
    for (char c : lower.substr(1)) {
        if (c < '0' || c > '9') return 0;
        number = number * 10 + static_cast<unsigned>(c - '0');
    }
    return number <= kFunctionKeys ? kF1 + number - 1 : 0;
}

unsigned CodeOf(std::string_view name) {
    if (name.size() == 1) {
        const auto code = static_cast<unsigned>(std::toupper(static_cast<unsigned char>(name[0])));
        return IsLetterOrDigit(code) ? code : 0;
    }
    const std::string lower = ToLowerAscii(name);
    for (const NamedKey& key : kNamedKeys) {
        if (ToLowerAscii(key.name) == lower) return key.code;
    }
    return FunctionKey(lower);
}

std::string NameOf(unsigned code) {
    if (IsLetterOrDigit(code)) return std::string(1, static_cast<char>(code));
    if (code >= kF1 && code < kF1 + kFunctionKeys) return "F" + std::to_string(code - kF1 + 1);
    for (const NamedKey& key : kNamedKeys) {
        if (key.code == code) return std::string(key.name);
    }
    return {};
}

std::vector<std::string_view> PartsOf(std::string_view text) {
    std::vector<std::string_view> parts;
    while (true) {
        const size_t plus = text.find('+');
        const std::string_view part = TrimSpace(text.substr(0, plus));
        if (!part.empty()) parts.push_back(part);
        if (plus == std::string_view::npos) return parts;
        text.remove_prefix(plus + 1);
    }
}

std::nullopt_t Refuse(std::string* problem, const char* why, std::string_view what = {}) {
    if (problem) *problem = why + std::string(what);
    return std::nullopt;
}

}  // namespace

bool KeyStandsAlone(unsigned key) {
    return (key >= kF1 && key < kF1 + kFunctionKeys) || (key >= kFirstMediaKey && key <= kLastMediaKey);
}

std::optional<ShortcutKeys> ReadShortcut(std::string_view text, std::string* problem) {
    std::vector<std::string_view> parts = PartsOf(text);
    if (parts.empty()) return Refuse(problem, "empty shortcut");
    const std::string_view name = parts.back();
    parts.pop_back();
    ShortcutKeys keys;
    for (std::string_view part : parts) {
        const std::string lower = ToLowerAscii(part);
        bool known = false;
        for (const ModifierName& modifier : kModifiers) {
            if (modifier.written != lower) continue;
            keys.*modifier.field = known = true;
        }
        if (!known) return Refuse(problem, "unknown modifier: ", part);
    }
    keys.key = CodeOf(name);
    if (keys.key == 0) return Refuse(problem, "unknown key: ", name);
    if (parts.empty() && !KeyStandsAlone(keys.key)) return Refuse(problem, "shortcut without a modifier: ", text);
    return keys;
}

std::string ShortcutText(const ShortcutKeys& keys) {
    const std::string name = NameOf(keys.key);
    if (name.empty()) return {};
    std::string text;
    for (const auto& [written, field] : kWritten) {
        if (keys.*field) text += std::string(written) + "+";
    }
    if (text.empty() && !KeyStandsAlone(keys.key)) return {};
    return text + name;
}

std::string ShownShortcut(std::string_view text) {
    std::string shown;
    for (std::string_view part : PartsOf(text)) {
        const std::string key = "key." + std::string(part);
        const std::string name = i18n::Text(key);
        shown += (shown.empty() ? "" : "+") + (name == key ? std::string(part) : name);  // a letter has no text of its own
    }
    return shown;
}

}  // namespace ampify
