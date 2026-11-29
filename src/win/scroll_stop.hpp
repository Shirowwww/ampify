#pragma once
// A mouse press stops a list still gliding from the wheel, as a tap does on a phone. Apple's pages ease each turn of
// the wheel over a few tenths of a second: a double click begun meanwhile had its two clicks on two rows, and played
// nothing, or the row that slid under the pointer by the second click (the one above, scrolling up).

#if defined(AMPIFY_WITH_XAML)

namespace ampify {
class Journal;
}

namespace ampify::win {

// Puts the press handler on the main window's content, or checks it is still there. Interface thread only, cheap once
// in place.
void KeepScrollStop(Journal& journal) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
