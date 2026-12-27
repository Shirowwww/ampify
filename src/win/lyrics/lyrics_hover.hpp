#pragma once
// Makes a synced line light up under the pointer wherever a click on it is taken (issue #51). Apple's button takes the
// click over the whole line, but the line itself only sees the pointer on its text: not between the words and their
// translation, nor between two lines.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

#include <cstddef>

namespace ampify::win {

// Every line under `view`, Apple's KaraokeLyricsView; returns how many there are. Apple builds them anew with each song,
// so callers repeat it. Interface thread only.
std::size_t LetLinesFeelPointer(const winrt::Microsoft::UI::Xaml::FrameworkElement& view);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
