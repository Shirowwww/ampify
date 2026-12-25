#pragma once
// Keeps Apple's word-by-word lyrics as sharp as the text around them: its words lie on whole pixels, unstretched
// (src/core/ui/lyrics_sharp.*). The lyrics follower (lyrics_fill.cpp) knows the hosts.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace ampify::win {

// The pixels of the element's screen in one unit of its layout; 1 while it stands in no window.
float ScreenScaleOf(const winrt::Microsoft::UI::Xaml::UIElement& element);

// Lays the words a host shows on whole pixels, unstretched. `lifted`: Ampify raises the words being sung, and lays them
// on the pixels itself (LiftWords). They are moved once rather than snapped by the compositor: snapped, they would rise
// and scroll in steps of a pixel. Quick on a host already done, so that it runs again and again: Apple draws a line anew
// when it starts and stops being sung. True when the host shows rows being sung.
bool KeepWordsSharp(const winrt::Microsoft::UI::Xaml::Controls::Border& host, bool lifted);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
