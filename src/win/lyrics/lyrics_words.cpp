#include "lyrics_words.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Foundation.h>

#include <optional>
#include <string_view>
#include <vector>

#include "../../core/player/amp_abi.hpp"
#include "../../core/ui/lyrics_words.hpp"
#include "lyrics_model.hpp"

namespace ampify::win {

namespace {

namespace amp = ampify::amp;

constexpr uint64_t kLookEveryMs = 3000;  // Apple may fill a line's pronunciation after the line

std::u16string TextAt(const rt::Ref& object, int slot) {
    winrt::hstring text;
    if (FAILED(rt::CallSlot(object, slot, winrt::put_abi(text)))) return {};
    return std::u16string(reinterpret_cast<const char16_t*>(text.c_str()), text.size());
}

bool SetTextAt(const rt::Ref& object, int slot, const std::u16string& text) {
    const winrt::hstring value(std::wstring_view(reinterpret_cast<const wchar_t*>(text.data()), text.size()));
    return SUCCEEDED(rt::CallSlot(object, slot, winrt::get_abi(value)));
}

// One text of a line and the words Apple lays out from it. The words first: the view reads them again as it lays the
// new text out. All or nothing: Apple draws only the words it finds in the line's text.
bool KeepWhole(const rt::Ref& line, int wordsSlot, int getText, int putText) {
    const std::vector<rt::Ref> words = WordsOf(line, wordsSlot);
    if (words.empty()) return false;
    std::vector<std::u16string> texts;
    for (const rt::Ref& word : words) texts.push_back(TextAt(word, amp::kKaraokeLyricsWordGetWord));
    const std::optional<WholeWords> whole = KeepWordsWhole(TextAt(line, getText), texts);
    if (!whole) return false;
    bool written = true;
    for (size_t i = 0; i < words.size() && written; i++) {
        if (whole->words[i] != texts[i]) {
            written = SetTextAt(words[i], amp::kKaraokeLyricsWordPutWord, whole->words[i]);
        }
    }
    if (written && SetTextAt(line, putText, whole->line)) return true;
    for (size_t i = 0; i < words.size(); i++) {
        if (whole->words[i] != texts[i]) SetTextAt(words[i], amp::kKaraokeLyricsWordPutWord, texts[i]);
    }
    return false;
}

}  // namespace

size_t KeepLyricsWordsWhole(const winrt::Microsoft::UI::Xaml::FrameworkElement& view, const std::string& trackKey,
                            uint64_t nowMs, WholeWordsMemo& memo) {
    rt::Ref lines = LyricsLinesOf(view);
    if (!lines) return 0;
    const uint32_t count = LyricsCount(lines);
    const bool same = memo.lines && memo.lines.SameObject(lines) && count == memo.count && trackKey == memo.trackKey;
    if (same && nowMs < memo.nextLookMs) return 0;
    memo = {lines, count, trackKey, nowMs + kLookEveryMs};
    size_t changed = 0;
    for (uint32_t i = 0; i < count; i++) {
        rt::Ref line = LyricsAt(lines, i);
        if (!line) continue;
        const bool sung = KeepWhole(line, amp::kKaraokeLyricsLineWords, amp::kKaraokeLyricsLineText,
                                    amp::kKaraokeLyricsLinePutText);
        const bool spelt = KeepWhole(line, amp::kKaraokeLyricsLinePronunciationWords,
                                     amp::kKaraokeLyricsLinePronunciationText,
                                     amp::kKaraokeLyricsLinePutPronunciationText);
        if (sung || spelt) changed++;
    }
    return changed;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
