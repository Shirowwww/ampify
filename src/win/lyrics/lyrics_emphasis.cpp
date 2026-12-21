#include "lyrics_emphasis.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Foundation.h>

#include <atomic>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include "../../core/player/amp_abi.hpp"
#include "../system/hook.hpp"  // last: windows.h's macros would rename members of the projection headers above

namespace ampify::win {

namespace {

namespace amp = ampify::amp;

std::atomic<int> g_mode{static_cast<int>(LyricsEmphasis::Auto)};

// A look reads every word of the song (a few hundred calls, well under a millisecond). Again every few seconds:
// Apple may fill a line's pronunciation after the line.
constexpr uint64_t kLookEveryMs = 3000;
// The sung words, the background voice's, and their pronunciation (pinyin, romaji), each a list of its own.
constexpr int kWordLists[] = {amp::kKaraokeLyricsLineWords, amp::kKaraokeLyricsLineBackgroundWords,
                              amp::kKaraokeLyricsLinePronunciationWords,
                              amp::kKaraokeLyricsLinePronunciationBackgroundWords};

// The words listed by every view, by identity, with how many views list each. An SRW lock: the hook may not throw.
SRWLOCK g_silencedLock = SRWLOCK_INIT;
std::unordered_map<void*, uint32_t> g_silenced;

using ReadEligibleFn = HRESULT(STDMETHODCALLTYPE*)(void* word, uint8_t* eligible);
std::atomic<ReadEligibleFn> g_readEligible{nullptr};  // Apple's get_IsEmphasisEligible

bool Silenced(void* word) noexcept {
    AcquireSRWLockShared(&g_silencedLock);
    const bool found = g_silenced.find(word) != g_silenced.end();
    ReleaseSRWLockShared(&g_silencedLock);
    return found;
}

// IKaraokeLyricsWord.get_IsEmphasisEligible, which Apple's view reads as a word starts.
HRESULT STDMETHODCALLTYPE ReadEligible(void* word, uint8_t* eligible) noexcept {
    const HRESULT result = g_readEligible.load(std::memory_order_acquire)(word, eligible);
    if (SUCCEEDED(result) && eligible && *eligible && CurrentLyricsEmphasis() != LyricsEmphasis::Always &&
        Silenced(word)) {
        *eligible = 0;
    }
    return result;
}

// Placed once for the life of the process, the first time a word is to lose the effect: every word shares the entry.
// Returns the outcome to log, empty when it was placed before.
std::string PlaceHook(const rt::Ref& word) {
    static std::mutex lock;
    static bool tried = false;
    std::lock_guard guard(lock);
    if (tried) return {};
    tried = true;
    void** entry = VtableEntry(word.Get(), amp::kKaraokeLyricsWordGetEmphasisEligible);
    // Published first, with the method the entry holds now, which is what HookVtableEntry hands back.
    g_readEligible.store(reinterpret_cast<ReadEligibleFn>(*entry), std::memory_order_release);
    void* original = nullptr;
    std::string why;
    if (!HookVtableEntry(entry, reinterpret_cast<void*>(&ReadEligible), &original, why)) {
        return "the glow on long words stays: " + why;
    }
    g_readEligible.store(reinterpret_cast<ReadEligibleFn>(original), std::memory_order_release);
    return "the glow on long words follows apple.lyricsEmphasis";
}

void List(const std::vector<rt::Ref>& words) {
    AcquireSRWLockExclusive(&g_silencedLock);
    for (const rt::Ref& word : words) g_silenced[word.Get()]++;
    ReleaseSRWLockExclusive(&g_silencedLock);
}

void Unlist(const std::vector<rt::Ref>& words) {
    AcquireSRWLockExclusive(&g_silencedLock);
    for (const rt::Ref& word : words) {
        auto found = g_silenced.find(word.Get());
        if (found != g_silenced.end() && --found->second == 0) g_silenced.erase(found);
    }
    ReleaseSRWLockExclusive(&g_silencedLock);
}

uint32_t SizeOf(const rt::Ref& vector) {
    uint32_t size = 0;
    return SUCCEEDED(rt::CallSlot(vector, rt::kVectorSizeSlot, &size)) ? size : 0;
}

rt::Ref At(const rt::Ref& vector, uint32_t index) {
    rt::Ref item;
    if (FAILED(rt::CallSlot(vector, rt::kVectorGetAtSlot, index, item.Put()))) item.Reset();
    return item;
}

// The view model's lines, as IVector<KaraokeLyricsLine>, or empty: the view holds its model through x:Bind.
rt::Ref LinesOf(const winrt::Microsoft::UI::Xaml::FrameworkElement& view) {
    rt::Ref unknown(winrt::detach_abi(view.as<winrt::Windows::Foundation::IUnknown>()));
    rt::Ref viewInterface, inspectable, model, object, lines;
    const amp::KaraokeLyricsViewLayout* layout = rt::QueryLayout(unknown, amp::kKaraokeLyricsViewLayouts, viewInterface);
    if (!layout || FAILED(rt::CallSlot(viewInterface, layout->viewModel, inspectable.Put())) || !inspectable ||
        !rt::Query(inspectable, rt::GuidOf(amp::kIidKaraokeLyricsViewModel), model) ||
        FAILED(rt::CallSlot(model, amp::kKaraokeLyricsViewModelLines, object.Put())) || !object ||
        !rt::Query(object, rt::GuidOf(amp::kIidVectorOfKaraokeLyricsLine), lines)) {
        return {};
    }
    return lines;
}

bool KeepsLine(LyricsEmphasis mode, const rt::Ref& line) {
    winrt::hstring text;
    if (FAILED(rt::CallSlot(line, amp::kKaraokeLyricsLineText, winrt::put_abi(text)))) return true;
    return KeepsEmphasis(mode, std::u16string_view(reinterpret_cast<const char16_t*>(text.c_str()), text.size()));
}

// The words of one of a line's word lists, as the view reads them: the list's items are IKaraokeLyricsWord.
void AddWords(const rt::Ref& line, int slot, std::vector<rt::Ref>& words) {
    rt::Ref object, list;
    if (FAILED(rt::CallSlot(line, slot, object.Put())) || !object ||
        !rt::Query(object, rt::GuidOf(amp::kIidVectorOfKaraokeLyricsWord), list)) {
        return;
    }
    const uint32_t count = SizeOf(list);
    for (uint32_t i = 0; i < count; i++) {
        if (rt::Ref word = At(list, i)) words.push_back(std::move(word));
    }
}

std::vector<rt::Ref> SilencedWords(LyricsEmphasis mode, const rt::Ref& lines, uint32_t count) {
    std::vector<rt::Ref> words;
    if (mode == LyricsEmphasis::Always) return words;
    for (uint32_t i = 0; i < count; i++) {
        rt::Ref line = At(lines, i);
        if (!line || KeepsLine(mode, line)) continue;
        for (int list : kWordLists) AddWords(line, list, words);
    }
    return words;
}

bool SameWords(const std::vector<rt::Ref>& a, const std::vector<rt::Ref>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i].Get() != b[i].Get()) return false;
    }
    return true;
}

}  // namespace

void SetLyricsEmphasis(LyricsEmphasis mode) noexcept { g_mode.store(static_cast<int>(mode)); }

LyricsEmphasis CurrentLyricsEmphasis() noexcept { return static_cast<LyricsEmphasis>(g_mode.load()); }

std::optional<EmphasisLook> FollowEmphasis(const winrt::Microsoft::UI::Xaml::FrameworkElement& view,
                                           const std::string& trackKey, uint64_t nowMs, EmphasisMemo& memo) {
    const LyricsEmphasis mode = CurrentLyricsEmphasis();
    rt::Ref lines = LinesOf(view);
    const uint32_t count = lines ? SizeOf(lines) : 0;
    const bool sameLines = lines ? memo.lines && memo.lines.SameObject(lines) : !memo.lines;
    const bool fresh = !sameLines || count != memo.count || trackKey != memo.trackKey || mode != memo.mode;
    if (!fresh && nowMs < memo.nextLookMs) return std::nullopt;
    memo.nextLookMs = nowMs + kLookEveryMs;
    memo.lines = lines;
    memo.count = count;
    memo.trackKey = trackKey;
    memo.mode = mode;
    std::vector<rt::Ref> words = SilencedWords(mode, lines, count);
    EmphasisLook look{words.size(), fresh, {}};
    if (SameWords(words, memo.silenced)) return look;
    if (!words.empty()) look.hook = PlaceHook(words.front());
    List(words);  // before the old ones go: a word in both is never left out in between
    Unlist(memo.silenced);
    memo.silenced = std::move(words);
    return look;
}

void ForgetEmphasis(EmphasisMemo& memo) {
    Unlist(memo.silenced);
    memo = EmphasisMemo{};
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
