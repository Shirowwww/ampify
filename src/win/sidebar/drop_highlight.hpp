#pragma once
// While a song is dragged over Apple's sidebar, the entry that would take it is lit in the accent: Apple shows nothing
// there, so a drop in a long list of playlists was a guess.

#if defined(AMPIFY_WITH_XAML)

namespace ampify {
class Journal;
}

namespace ampify::win {

// Listens to the drags that cross Apple's sidebar, or checks it still does. Interface thread only; cheap once in
// place.
void KeepDropHighlight(Journal& journal) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
