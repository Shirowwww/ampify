#pragma once
// apple.sidebarWidth: the right edge of Apple's open sidebar takes a drag, as Spotify's did, and the width stays from
// one start to the next; a double click on the edge gives Apple's width back. The pages take what the sidebar leaves.

#if defined(AMPIFY_WITH_XAML)

namespace ampify {
class Journal;
}

namespace ampify::win {

// Puts the drag handle on the sidebar and the stored width on Apple's NavigationView, or checks they are still there.
// Interface thread only; cheap once in place.
void KeepSidebarWidth(Journal& journal) noexcept;

// The stored width (core/ui/sidebar_width.hpp), applied at the next KeepSidebarWidth. Any thread.
void SetSidebarWidth(int width) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
