#pragma once
// Since 1.1795 Apple keeps its synced lines all but transparent and shows a blurred copy of them beside
// (Border#FadeOverlay). What Ampify draws with the lines themselves is then invisible: while something of Ampify's
// needs them, the lines show and the copy does not.

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

namespace ampify::win {

// Who needs the lines themselves: Apple's copy comes back once nobody does.
enum class OwnLines : unsigned {
    Window = 1,  // only a few lines show (lyrics_window.cpp)
    Filter = 2,  // a theme filters them (element_blur.cpp)
};

// Whether `element` is what holds Apple's lines beside their copy.
bool HoldsLyricsLines(const winrt::Microsoft::UI::Xaml::UIElement& element);

// Shows the lines of `host` (HoldsLyricsLines) for `who`, or lets go of them. Cheap when nothing changes, so callers
// repeat it: Apple may write its opacities again. Interface thread only.
void ShowOwnLines(const winrt::Microsoft::UI::Xaml::UIElement& host, OwnLines who, bool show);

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
