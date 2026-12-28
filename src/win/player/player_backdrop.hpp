#pragma once
// The moving artwork behind Apple's full-screen player (its ImmersionLockup) is drawn at every frame, seen or not: once
// opened, the player kept Apple Music at about 70 % of a processor core after it closed, music paused. It is held on
// its last frame while the player is closed or minimized, and while a theme hides it (opacity: 0).

#if defined(AMPIFY_WITH_XAML)

#include <winrt/Microsoft.UI.Xaml.h>

namespace ampify {
class Journal;
}

namespace ampify::win {

// Follows the backdrop of `player`, Apple's full-screen player window. Cheap when called again: a backdrop is hooked
// once. Interface thread only.
void RestPlayerBackdrop(const winrt::Microsoft::UI::Xaml::Window& player, Journal& journal) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
