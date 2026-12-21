#pragma once
// apple.libraryStatus = always: the add (+), download and downloaded marks of a song's row show on every row, not only
// under the pointer. On an artist's page, a chart or an album of the catalog, a + then tells a song that is not in the
// library from one that is. Apple's own button does it: its row sets IsHovering on it under the pointer, and Ampify
// keeps that set, so a click on a mark does what it does under the pointer.

#if defined(AMPIFY_WITH_XAML)

namespace ampify {
class Journal;
}

namespace ampify::win {

// Shows the marks on the rows of the main window, or gives them back to the pointer. Interface thread only.
void KeepLibraryStatus(Journal& journal) noexcept;

// apple.libraryStatus, applied at the next KeepLibraryStatus. Any thread.
void SetLibraryStatusShown(bool shown) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
