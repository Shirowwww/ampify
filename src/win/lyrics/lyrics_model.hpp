#pragma once
// The lines and words behind one of Apple's lyrics views, read through its view model (slots in amp_abi.hpp): what
// apple.lyricsEmphasis and the words kept whole (lyrics_words.cpp) both need. The interface thread of the view.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

#include <cstdint>
#include <vector>

#include "../xaml/winrt_abi.hpp"

namespace ampify::win {

// The view model's lines, as IVector<KaraokeLyricsLine>, or empty: the view holds its model through x:Bind.
rt::Ref LyricsLinesOf(const winrt::Microsoft::UI::Xaml::FrameworkElement& view);

// How many items a vector holds, and one of them; 0 and empty when it does not answer.
uint32_t LyricsCount(const rt::Ref& vector);
rt::Ref LyricsAt(const rt::Ref& vector, uint32_t index);

// The words of one of a line's word lists (its getter's slot), as the view reads them: IKaraokeLyricsWord each.
std::vector<rt::Ref> WordsOf(const rt::Ref& line, int slot);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
