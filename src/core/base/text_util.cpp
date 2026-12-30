#include "text_util.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

#include "shared_file.hpp"

namespace ampify {

namespace {

// The number at the start of `text`, then `text` moves past the one separator that ends it. No digits count as 0.
uint64_t TakeVersionPart(std::string_view& text) {
    uint64_t value = 0;
    size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
        value = value * 10 + static_cast<uint64_t>(text[digits] - '0');
        ++digits;
    }
    text.remove_prefix(std::min(digits + 1, text.size()));
    return value;
}

std::string_view WithoutVersionPrefix(std::string_view version) {
    return !version.empty() && (version.front() == 'v' || version.front() == 'V') ? version.substr(1) : version;
}

// UTF-16 as UTF-8. path::u8string() throws on half a surrogate pair, which Windows allows in a file name: it becomes
// U+FFFD here, and the text then names no file.
template <typename Utf16>
std::string Utf16ToUtf8(const Utf16& wide) {
    std::string out;
    out.reserve(wide.size());
    for (size_t at = 0; at < wide.size(); at++) {
        uint32_t code = wide[at];
        const uint32_t next = at + 1 < wide.size() ? wide[at + 1] : 0;
        if (code >= 0xD800 && code < 0xDC00 && next >= 0xDC00 && next < 0xE000) {
            code = 0x10000 + ((code - 0xD800) << 10) + (next - 0xDC00);
            at++;
        } else if (code >= 0xD800 && code < 0xE000) {
            code = 0xFFFD;
        }
        AppendUtf8(out, code);
    }
    return out;
}

}  // namespace

std::string_view TrimSpace(std::string_view text) {
    size_t first = 0;
    size_t last = text.size();
    while (first < last && std::isspace(static_cast<unsigned char>(text[first]))) first++;
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) last--;
    return text.substr(first, last - first);
}

std::optional<std::string> ReadWholeFile(const std::filesystem::path& file) {
    std::ifstream in = OpenShared(file);
    if (!in) return std::nullopt;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string TextAsUtf8(std::string bytes) {
    const bool littleEndian = bytes.starts_with("\xFF\xFE");
    if (!littleEndian && !bytes.starts_with("\xFE\xFF")) return bytes;
    std::u16string units;
    for (size_t at = 2; at + 1 < bytes.size(); at += 2) {
        const auto first = static_cast<unsigned char>(bytes[at]), second = static_cast<unsigned char>(bytes[at + 1]);
        units.push_back(static_cast<char16_t>(littleEndian ? first | second << 8 : first << 8 | second));
    }
    return Utf16ToUtf8(units);
}

WriteResult WriteFileAtomically(const std::filesystem::path& file, std::string_view bytes, Flush flush) {
    const std::filesystem::path temporary = TemporaryBeside(file);
    std::error_code ec;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();  // a small text only reaches the disk here: a full one says so now, not at the write
        if (!out) {
            std::filesystem::remove(temporary, ec);
            return WriteResult::CannotWrite;
        }
    }
    if (flush == Flush::OnDisk) FlushToDisk(temporary);
    if (MoveOver(temporary, file)) {
        RemoveLeftovers(file);
        return WriteResult::Written;
    }
    std::filesystem::remove(temporary, ec);
    return WriteResult::CannotReplace;
}

bool WriteTextFile(const std::filesystem::path& file, const std::string& text, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec) {
        error = "cannot create folder: " + PathToUtf8(file.parent_path());
        return false;
    }

    switch (WriteFileAtomically(file, text)) {
        case WriteResult::CannotWrite: error = "cannot write: " + PathToUtf8(file); return false;
        case WriteResult::CannotReplace: error = "cannot replace: " + PathToUtf8(file); return false;
        case WriteResult::Written: break;
    }
    return true;
}

namespace {

// The length of the well-formed UTF-8 character at `at`, or 0 when the bytes there are not one.
size_t Utf8CharacterAt(std::string_view text, size_t at) {
    const auto byte = [&](size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char lead = byte(at);
    if (lead < 0x80) return 1;
    size_t length = 0;
    unsigned char low = 0x80, high = 0xBF;  // the range of the byte after the lead
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        if (lead == 0xE0) low = 0xA0;   // no overlong form
        if (lead == 0xED) high = 0x9F;  // no surrogate
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        if (lead == 0xF0) low = 0x90;   // no overlong form
        if (lead == 0xF4) high = 0x8F;  // nothing above U+10FFFF
    } else {
        return 0;
    }
    if (at + length > text.size()) return 0;
    if (byte(at + 1) < low || byte(at + 1) > high) return 0;
    for (size_t i = 2; i < length; i++) {
        if (byte(at + i) < 0x80 || byte(at + i) > 0xBF) return 0;
    }
    return length;
}

}  // namespace

bool IsUtf8(std::string_view text) {
    for (size_t at = 0; at < text.size();) {
        const size_t length = Utf8CharacterAt(text, at);
        if (length == 0) return false;
        at += length;
    }
    return true;
}

namespace {

// UTF-8 bytes.
const std::pair<const char*, const char*> kFoldedLetters[] = {
    {"\xC3\xA9", "e"}, {"\xC3\xA8", "e"}, {"\xC3\xAA", "e"}, {"\xC3\xAB", "e"}, {"\xC3\x89", "e"}, {"\xC3\x88", "e"},
    {"\xC3\xA0", "a"}, {"\xC3\xA2", "a"}, {"\xC3\x80", "a"}, {"\xC3\xB4", "o"}, {"\xC3\x94", "o"}, {"\xC3\xAE", "i"},
    {"\xC3\xAF", "i"}, {"\xC3\xB9", "u"}, {"\xC3\xBB", "u"}, {"\xC3\xBC", "u"}, {"\xC3\x99", "u"}, {"\xC3\xA7", "c"},
    {"\xC3\x87", "c"},
    // German, Spanish and Portuguese.
    {"\xC3\xA4", "a"}, {"\xC3\x84", "a"}, {"\xC3\xA1", "a"}, {"\xC3\x81", "a"}, {"\xC3\xA3", "a"}, {"\xC3\x83", "a"},
    {"\xC3\xB6", "o"}, {"\xC3\x96", "o"}, {"\xC3\xB3", "o"}, {"\xC3\x93", "o"}, {"\xC3\xB5", "o"}, {"\xC3\x95", "o"},
    {"\xC3\x9C", "u"}, {"\xC3\xBA", "u"}, {"\xC3\x9A", "u"}, {"\xC3\xAD", "i"}, {"\xC3\x8D", "i"}, {"\xC3\xB1", "n"},
    {"\xC3\x91", "n"}, {"\xC3\x9F", "ss"},
    // Italian, then the capitals French writes less often, and the Russian yo, which most people type as ye.
    {"\xC3\xAC", "i"}, {"\xC3\x8C", "i"}, {"\xC3\xB2", "o"}, {"\xC3\x92", "o"}, {"\xC3\x8A", "e"}, {"\xC3\x8B", "e"},
    {"\xC3\x82", "a"}, {"\xC3\x8E", "i"}, {"\xC3\x8F", "i"}, {"\xC3\x9B", "u"}, {"\xD0\x81", "\xD0\xB5"},
    {"\xD1\x91", "\xD0\xB5"},
    // Danish, Norwegian and Swedish.
    {"\xC3\xA5", "a"}, {"\xC3\x85", "a"}, {"\xC3\xB8", "o"}, {"\xC3\x98", "o"},
};

// The capitals of the Russian alphabet, U+0410 to U+042F, in lower case.
void LowerCyrillic(std::string& text) {
    for (size_t at = text.find('\xD0'); at != std::string::npos && at + 1 < text.size(); at = text.find('\xD0', at + 2)) {
        const auto second = static_cast<unsigned char>(text[at + 1]);
        if (second < 0x90 || second > 0xAF) continue;
        const bool isLater = second >= 0xA0;  // its lower case starts with D1
        if (isLater) text[at] = '\xD1';
        text[at + 1] = static_cast<char>(isLater ? second - 0x20 : second + 0x20);
    }
}

}  // namespace

std::string FoldedText(std::string_view text) {
    std::string folded(text);
    for (const auto& [accented, plain] : kFoldedLetters) {
        for (size_t at = folded.find(accented); at != std::string::npos; at = folded.find(accented, at)) {
            folded.replace(at, std::char_traits<char>::length(accented), plain);
        }
    }
    LowerCyrillic(folded);
    return ToLowerAscii(folded);
}

std::filesystem::path Utf8ToPath(std::string_view text) {
#ifndef _WIN32
    return std::filesystem::path(std::string(text));
#else
    std::u8string utf8;
    utf8.reserve(text.size());
    for (size_t at = 0; at < text.size();) {
        const size_t length = Utf8CharacterAt(text, at);
        if (length == 0) {
            utf8 += u8"\uFFFD";
            at++;
            continue;
        }
        for (size_t i = 0; i < length; i++) {
            utf8.push_back(static_cast<char8_t>(static_cast<unsigned char>(text[at + i])));
        }
        at += length;
    }
    return std::filesystem::path(utf8);
#endif
}

std::string PathToUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
    return Utf16ToUtf8(path.native());
#else
    return path.string();
#endif
}

std::string GenericPathToUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
    return Utf16ToUtf8(path.generic_wstring());
#else
    return path.generic_string();
#endif
}

void AppendUtf8(std::string& out, uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

size_t CodePointCount(std::string_view text) {
    // Every byte that is not a UTF-8 continuation byte starts a character.
    return static_cast<size_t>(std::count_if(text.begin(), text.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    }));
}

std::string_view ClipUtf8(std::string_view text, size_t maxBytes) {
    if (text.size() <= maxBytes) return text;
    size_t cut = maxBytes;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) cut--;
    return text.substr(0, cut);
}

std::string ShortestNumberText(double value) {
    char buffer[32];
    if (std::floor(value) == value && std::fabs(value) < 9e15) {
        std::snprintf(buffer, sizeof buffer, "%lld", static_cast<long long>(value));
        return buffer;
    }
    auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
    return error == std::errc() ? std::string(buffer, end) : std::to_string(value);
}

double RoundToStep(double value, double step) {
    if (!(step > 0) || !std::isfinite(value)) return value;
    constexpr int kMaxDecimals = 9;
    int decimals = std::clamp(static_cast<int>(std::ceil(-std::log10(step) - 1e-9)), 0, kMaxDecimals);
    double scale = std::pow(10.0, decimals);
    return std::round(value * scale) / scale;
}

bool IsSettingKey(std::string_view key) {
    constexpr size_t kMaxSettingKey = 32;
    const auto lowerOrDigit = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (key.empty() || key.size() > kMaxSettingKey || !lowerOrDigit(key.front())) return false;
    return std::all_of(key.begin(), key.end(), [&](char c) { return lowerOrDigit(c) || c == '-'; });
}

int CompareDottedVersions(std::string_view left, std::string_view right) {
    left = WithoutVersionPrefix(left);
    right = WithoutVersionPrefix(right);
    while (!left.empty() || !right.empty()) {
        uint64_t a = TakeVersionPart(left);
        uint64_t b = TakeVersionPart(right);
        if (a != b) return a < b ? -1 : 1;
    }
    return 0;
}

}  // namespace ampify
