#pragma once
// Apple's moving artworks (home cards, albums, artists) are videos that Windows may show on a display plane of their
// own. With G-SYNC on for windows, the screen left and entered its variable rate each time one came or went, and some
// monitors go black for a moment at each change. A video just short of opaque is blended with the page instead.
// They also loop, and Windows keeps video memory at each loop (src/win/artwork/video_rewind.hpp).

#if defined(AMPIFY_WITH_XAML)

#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>

#include "../../core/base/journal.hpp"

namespace ampify::win {

// Every MediaPlayerPresenter of the window, as a walk of the tree found them. Interface thread only.
void BlendVideos(const std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement>& presenters) noexcept;

// The same presenters, in any of Apple's windows: their videos loop without keeping memory. The window's thread.
void RewindVideos(const std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement>& presenters) noexcept;

// Does both, and looks for them itself while no theme walks the tree. Called at each tick of the main window's tweaks.
void KeepVideos(Journal& journal) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
