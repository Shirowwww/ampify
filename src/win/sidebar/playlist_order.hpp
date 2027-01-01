#pragma once
// apple.order.playlists: the playlists under Playlists in the sidebar, in an order of the user's own. Apple Music lists
// them by name and takes no drag. Apple's own list of the group is sorted in place, the same objects in the order
// chosen on the settings page: the group keeps Apple's list and its binding, so playlists still come and go as Apple
// says, and a click, a drop or a menu on an entry does what it does on Apple's. Playlists the order does not name keep
// their place.

#if defined(AMPIFY_WITH_XAML)

#include <cstdint>
#include <string>
#include <vector>

#include "user_order.hpp"

namespace ampify::win {

// The playlists of the sidebar, in the order shown. Key and label: the playlist's name. Interface thread only.
std::vector<OrderEntry> PlaylistEntries() noexcept;

// Apple's order of the playlists, for "Apple's order" on the settings page. Interface thread only.
std::vector<std::string> ApplePlaylistOrder() noexcept;

// apple.order.playlists, from the settings (apple_tweak.cpp). Any thread.
void SetPlaylistOrder(std::vector<std::string> keys) noexcept;

// Puts the playlists in the chosen order, or back in Apple's when there is none. Interface thread only.
void KeepPlaylistOrder() noexcept;

// Opens the page of the playlist with that persistent id, as a click on its entry does. False when the sidebar does not
// list it: removed, in a folder, or too new. Interface thread only.
bool OpenPlaylistPage(std::uint64_t playlist) noexcept;

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
