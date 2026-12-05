#include "lyrics_emphasis.hpp"

#include <cstdint>

namespace ampify {

namespace {

// The scripts written without spaces, where Apple's lyrics make each character a word: Han ideographs (Chinese,
// Japanese kanji) and the Japanese kana. Hangul is written in spaced words, so Korean keeps the effect.
bool WrittenByCharacter(uint32_t code) {
    return (code >= 0x3040 && code <= 0x30FF) ||    // Hiragana, Katakana
           (code >= 0x31F0 && code <= 0x31FF) ||    // Katakana phonetic extensions
           (code >= 0x3400 && code <= 0x4DBF) ||    // CJK Extension A
           (code >= 0x4E00 && code <= 0x9FFF) ||    // CJK Unified Ideographs
           (code >= 0xF900 && code <= 0xFAFF) ||    // CJK Compatibility Ideographs
           (code >= 0xFF66 && code <= 0xFF9D) ||    // half-width Katakana
           (code >= 0x20000 && code <= 0x3FFFF);    // CJK Extensions B and beyond
}

}  // namespace

std::optional<LyricsEmphasis> ParseLyricsEmphasis(std::string_view value) {
    if (value == "auto") return LyricsEmphasis::Auto;
    if (value == "always") return LyricsEmphasis::Always;
    if (value == "never") return LyricsEmphasis::Never;
    return std::nullopt;
}

bool KeepsEmphasis(LyricsEmphasis mode, std::u16string_view lineText) {
    if (mode != LyricsEmphasis::Auto) return mode == LyricsEmphasis::Always;
    for (size_t i = 0; i < lineText.size(); i++) {
        uint32_t code = lineText[i];
        const bool pair = code >= 0xD800 && code <= 0xDBFF && i + 1 < lineText.size() && lineText[i + 1] >= 0xDC00 &&
                          lineText[i + 1] <= 0xDFFF;
        if (pair) code = 0x10000 + ((code - 0xD800) << 10) + (lineText[++i] - 0xDC00);
        if (WrittenByCharacter(code)) return false;
    }
    return true;
}

}  // namespace ampify
