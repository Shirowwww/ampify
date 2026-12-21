#pragma once
// The song playing, found in the list on screen: a playlist, an album, any of Apple Music's track lists. Each row's
// model tells whether it stands for the song playing (IItemStatusProvider.IsNowPlayingItem), so the row is found among
// all of the list's items, shown on screen or not, then scrolled to the middle of the page and selected, as a click
// would select it, without playing it.

#if defined(AMPIFY_WITH_XAML)

namespace ampify {
class Journal;
}

namespace ampify::win {

// Ampify.ui.goTo("song") on the page on screen. Interface thread only; false when no list on screen holds the song.
bool RevealPlayingRow(Journal& journal) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
