#pragma once
// The dancing bars beside the song playing. Apple loops them on the compositor, which then draws the window at every
// frame of the screen: on a 240 Hz one, more than half of what Apple Music asks of the processor while a song plays.
// Ampify keeps Apple's loop and has it go forward 60 times a second.

#if defined(AMPIFY_WITH_XAML)

#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>

#include "../../core/base/journal.hpp"

namespace ampify::win {

// Every control of that kind in the window, as the last walk of the tree found them: the ones that dance are kept.
// Interface thread only.
void SetPlayingBars(std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> controls);

// Those of rows built since: added to the ones above.
void AddPlayingBars(const std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement>& controls);

// Slows the loops that started since the last call. Called at each tick of the main window's tweaks.
void KeepPlayingBars(Journal& journal) noexcept;

// The same while nobody sees the main window: the slowed loops hold still.
void HoldPlayingBars() noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
