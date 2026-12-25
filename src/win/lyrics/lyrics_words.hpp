#pragma once
// Keeps each word of Apple's word-by-word lyrics on one row (src/core/ui/lyrics_words.hpp): its view model is given the
// same line and words with hyphens and spaces that do not break. The lyrics follower (lyrics_fill.cpp) finds the views.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

// The lines of a view last gone through.
struct WholeWordsMemo {
    rt::Ref lines;
    uint32_t count = 0;
    std::string trackKey;
    uint64_t nextLookMs = 0;
};

// Goes through the lines of one of Apple's lyrics views: at once when they or the song changed, otherwise every few
// seconds. Its interface thread. Returns how many lines it changed.
size_t KeepLyricsWordsWhole(const winrt::Microsoft::UI::Xaml::FrameworkElement& view, const std::string& trackKey,
                            uint64_t nowMs, WholeWordsMemo& memo);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
