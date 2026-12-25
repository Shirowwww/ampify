#include "lyrics_words.hpp"

#include <algorithm>

namespace ampify {

namespace {

constexpr char16_t kNoBreakSpace = u'\u00A0';
constexpr char16_t kNoBreakHyphen = u'\u2011';

}  // namespace

std::u16string UnbreakableWord(std::u16string_view word) {
    std::u16string whole(word);
    if (word.size() > kLongestWholeWord) return whole;
    for (size_t i = 0; i < whole.size(); i++) {
        if (whole[i] == u' ') whole[i] = kNoBreakSpace;
        if (whole[i] == u'-' && i + 1 < whole.size()) whole[i] = kNoBreakHyphen;
    }
    return whole;
}

std::vector<std::u16string> UnbreakableWords(std::span<const std::u16string> words) {
    std::vector<std::u16string> whole;
    whole.reserve(words.size());
    for (const std::u16string& word : words) whole.push_back(UnbreakableWord(word));
    return whole;
}

std::optional<WholeWords> KeepWordsWhole(std::u16string_view line, std::span<const std::u16string> words) {
    WholeWords whole{std::u16string(line), {words.begin(), words.end()}};
    bool changed = false;
    size_t from = 0;
    for (size_t i = 0; i < words.size(); i++) {
        const size_t at = words[i].empty() ? std::u16string_view::npos : line.find(words[i], from);
        if (at == std::u16string_view::npos) continue;
        from = at + words[i].size();
        std::u16string unbroken = UnbreakableWord(words[i]);
        if (unbroken == words[i]) continue;
        std::copy(unbroken.begin(), unbroken.end(), whole.line.begin() + static_cast<std::ptrdiff_t>(at));
        whole.words[i] = std::move(unbroken);
        changed = true;
    }
    if (!changed) return std::nullopt;
    return whole;
}

}  // namespace ampify
