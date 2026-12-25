#pragma once

// Apple lays a line of its word-by-word lyrics out as one text, which may break inside a word: at the hyphen of
// "semi-dark", at the space of two words timed as one. It then draws such a word once, over the box around both pieces:
// the piece on the second row never shows, and the light runs back to the start of the first row. The text Ampify gives
// Apple instead holds the same words with a hyphen and a space that do not break, so that a word goes down whole.
// Portable; the Windows side is src/win/lyrics/lyrics_words.cpp.

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

// A longer word may not fit on one row of the side pane: it has to break, and Apple's own places are the better ones.
inline constexpr size_t kLongestWholeWord = 20;

// `word` with its inner spaces and hyphens made unbreakable, one character for one. A hyphen that ends it stays: the
// line may break after it, between two words. Unchanged past kLongestWholeWord characters.
std::u16string UnbreakableWord(std::u16string_view word);

// The same for each of `words`, in order: background words, whose line has no text of its own to agree with.
std::vector<std::u16string> UnbreakableWords(std::span<const std::u16string> words);

struct WholeWords {
    std::u16string line;
    std::vector<std::u16string> words;  // as many as given, in order
};

// The line's text and its words with the words made unbreakable. Apple looks each word up in the line's text, in order:
// a word that is not found there keeps its text, so the two never disagree. nullopt when nothing changes.
std::optional<WholeWords> KeepWordsWhole(std::u16string_view line, std::span<const std::u16string> words);

}  // namespace ampify
