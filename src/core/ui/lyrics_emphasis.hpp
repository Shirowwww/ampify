#pragma once

// apple.lyricsEmphasis (issue #16): Apple Music grows and lights up a word sung long, letter by letter. In Chinese and
// Japanese, where each character is a word, every character gets it. Apple's view asks the lyrics model whether a word
// gets it (KaraokeLyricsWord.IsEmphasisEligible); Ampify answers no where the setting says
// (src/win/lyrics/lyrics_emphasis.cpp).

#include <optional>
#include <string_view>

namespace ampify {

enum class LyricsEmphasis {
    Auto,    // Apple's effect, except on lines written in Chinese or Japanese characters
    Always,  // Apple's own choice everywhere
    Never,   // no word grows or glows
};

// The setting's value ("auto", "always", "never"), or nullopt for anything else.
std::optional<LyricsEmphasis> ParseLyricsEmphasis(std::string_view value);

// Whether a line of these words, its text as Apple gives it (UTF-16), keeps the words Apple marks for the effect.
bool KeepsEmphasis(LyricsEmphasis mode, std::u16string_view lineText);

}  // namespace ampify
