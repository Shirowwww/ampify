#include "lyrics_model.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Windows.Foundation.h>

#include <utility>

#include "../../core/player/amp_abi.hpp"

namespace ampify::win {

namespace amp = ampify::amp;

rt::Ref LyricsLinesOf(const winrt::Microsoft::UI::Xaml::FrameworkElement& view) {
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

uint32_t LyricsCount(const rt::Ref& vector) {
    uint32_t size = 0;
    return SUCCEEDED(rt::CallSlot(vector, rt::kVectorSizeSlot, &size)) ? size : 0;
}

rt::Ref LyricsAt(const rt::Ref& vector, uint32_t index) {
    rt::Ref item;
    if (FAILED(rt::CallSlot(vector, rt::kVectorGetAtSlot, index, item.Put()))) item.Reset();
    return item;
}

std::vector<rt::Ref> WordsOf(const rt::Ref& line, int slot) {
    std::vector<rt::Ref> words;
    rt::Ref object, list;
    if (FAILED(rt::CallSlot(line, slot, object.Put())) || !object ||
        !rt::Query(object, rt::GuidOf(amp::kIidVectorOfKaraokeLyricsWord), list)) {
        return words;
    }
    const uint32_t count = LyricsCount(list);
    for (uint32_t i = 0; i < count; i++) {
        if (rt::Ref word = LyricsAt(list, i)) words.push_back(std::move(word));
    }
    return words;
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
