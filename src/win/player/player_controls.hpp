#pragma once

// Shuffle and repeat in Apple's full-screen player. Its transport has only previous, play and next; Ampify adds the
// main window's two buttons around them, with their style, icon and dot, sized like their neighbours. A click acts on
// the main window's own button (its automation peer), so Apple Music keeps a single state, and the copies follow
// that state while the player is open. Compiled only with AMPIFY_WITH_XAML.

#if defined(AMPIFY_WITH_XAML)

#include <windows.h>  // before the projection, as in the PCH: one macro state for the whole file (the CI builds without it)
#ifdef GetCurrentTime
#undef GetCurrentTime  // windows.h macro that breaks Storyboard::GetCurrentTime in the projection
#endif

#include <optional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/base/journal.hpp"
#include "player_buttons.hpp"

namespace ampify::win {

// Call on the interface thread, once the player's content exists. Does nothing when the buttons are there already,
// or when either window lacks what it needs (another Apple Music version): the log says which.
void AddPlayerControls(const winrt::Microsoft::UI::Xaml::UIElement& playerRoot,
                       const winrt::Microsoft::UI::Xaml::UIElement& mainRoot, Journal& journal) noexcept;

// Apple's dot under a mode button ("ShuffleButtonDot", "RepeatButtonDot") shows the mode on: visible, not see-through,
// and a fill that is not clear (repeat keeps its dot visible and only clears the fill while off, 1.1792). The theme
// engine's :checked reads it too (MarkCheckedByDot). Interface thread only.
bool DotLit(const winrt::Microsoft::UI::Xaml::FrameworkElement& dot) noexcept;

// apple.playerControls: off, the next opening adds nothing and an open player loses the two buttons. Any thread.
void SetPlayerControlsShown(bool shown) noexcept;

// The main window's shuffle and repeat buttons, for Ampify.player.shuffle() and the others (src/win/player/player_buttons.hpp).
// Interface thread only. Read: -1 for a button not found. Press: the button's own command, true when it was invoked.
MainPlayerModes ReadMainPlayerModes() noexcept;
bool PressMainPlayerButton(bool shuffle) noexcept;

// Apple's volume: the main window's volume control gets the slider position of `gain` (0 to 1), and Apple's own code
// sets the player volume and draws its slider. Interface thread only; true once the control holds the position.
bool SetMainPlayerVolume(double gain) noexcept;
// The start in ms of the line that the main window's lyrics view lights up (src/win/player/player_buttons.hpp), -1 while
// that view or its current line is not there. Interface thread only.
long long ReadLyricsLineStart() noexcept;
// The cover of the song playing, loaded by Apple's own artwork loader at about `pixels` wide (its library and catalog
// images, larger than the play bar's), or null. Interface thread only.
winrt::Microsoft::UI::Xaml::Media::ImageSource PlayingArtworkSource(double pixels) noexcept;
// The same for the queue entry whose PlayQueueItemID is `itemId` (AppleArtworkSource), or null. Interface thread only.
winrt::Microsoft::UI::Xaml::Media::ImageSource QueueArtworkImage(uint64_t itemId, double pixels) noexcept;
// The same for the cover of a playlist of the sidebar (Apple's SidebarItem), or null.
winrt::Microsoft::UI::Xaml::Media::ImageSource SidebarItemImage(const winrt::Windows::Foundation::IInspectable& item,
                                                                double pixels) noexcept;
// The catalog id (AdamId, digits) of the song playing, empty for a file that is not in the catalog. Interface thread only.
std::string PlayingCatalogId() noexcept;
// The song playing as Apple carries songs dragged or copied from its lists (SerializeContentDescriptors), library
// songs and files included; empty with the reason in `failure` when nothing plays or Apple writes none. Interface
// thread only.
std::string PlayingSongDescriptors(std::string& failure) noexcept;
// Whether the song playing is one of the user's favourites, as Apple's own menus show it; nothing when no song plays
// or Apple says it cannot be made one. Any interface thread.
std::optional<bool> PlayingFavorite() noexcept;
// Makes the song playing a favourite, or not, with Apple's own action (what the "Favorite" entry of its menus runs).
// False when Apple refused; the state changes a moment later. Any interface thread.
bool SetPlayingFavorite(bool favorite) noexcept;

// Why the last SetMainPlayerVolume failed, once (empty when it did not). Any thread.
std::string TakeMainPlayerVolumeProblem();

}  // namespace ampify::win

#endif
