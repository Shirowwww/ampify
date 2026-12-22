#pragma once

// What Ampify changes in Apple Music's own behaviour, from the "Apple Music" section of Ampify's settings
// page: its notifications, where its full-screen player goes and what closing its window does. The keys, their
// values and their defaults are rows of the settings catalogue (../settings_catalog.hpp); this reads them for the
// kernel and builds the page's choices. Portable, so the choices are tested under Linux.

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "../ui/lyrics_emphasis.hpp"
#include "../base/settings.hpp"
#include "../base/settings_catalog.hpp"

namespace ampify::uirender {

// Apple Music's notifications, such as the one of each new song: as Apple Music shows them, only when Apple Music is
// not the window in front, or never. Apple's own switch (Settings, General, Notifications) still applies first.
enum class NotificationRule { Apple, Background, Never };

// Where Apple's full-screen player goes, from Ampify's Now Playing button or Apple's own: the whole screen (Apple's
// way), over the Apple Music window, or in place of that window (one window, not two). Laid out by Ampify, a button
// beside its close button fills the screen with it and gives the window back.
enum class PlayerMode { Screen, Window, Replace };

// Whether the player hides the main window until it closes: in place of it, and only a main window on screen. From the
// mini player, Apple keeps the main window minimized and brings the mini player back on close: it stays Apple's.
constexpr bool PlayerReplacesMain(PlayerMode mode, bool mainVisible, bool mainMinimized) {
    return mode == PlayerMode::Replace && mainVisible && !mainMinimized;
}

struct AppleTweaks {
    NotificationRule notifications = NotificationRule::Apple;
    PlayerMode player = PlayerMode::Window;
    // Closing the window hides it behind an icon of the notification area; the music goes on (win/system/close_to_tray.cpp).
    bool closeToTray = false;
    // Shuffle and repeat added around the full-screen player's buttons (win/player/player_controls.cpp).
    bool playerControls = true;
    // Servers' IPv4 addresses tried before their IPv6 ones (core/kit/address_order.hpp, win/system/network_fix.cpp): songs stuck
    // at 0:00 where a server's IPv6 does not answer. Read at start: a change applies when Apple Music starts again.
    bool ipv4First = true;
    // Windows' automatic proxy detection (WPAD) skipped by Apple's network library, which waits for the network
    // before it answers (CFNetwork.dll, DetectAutoProxyUrl). Off by default; read at start (win/system/network_fix.cpp).
    bool proxyNoAutodetect = false;
    // The full-screen player's cover replaced by a sharper one when Apple's is shown larger than it is
    // (win/artwork/sharp_artwork.cpp).
    bool sharpArtwork = true;
    // A text cut with an ellipsis scrolls under the pointer (win/theme/text_marquee.cpp).
    bool textMarquee = true;
    // The sidebar's selection bar goes over the entries between, as WinUI means it (win/theme/selection_pill.cpp). On by
    // default; apple.sidebarSelection = apple leaves Apple's, cut at each entry.
    bool sidebarSelectionCrosses = true;
    // The sidebar folded to its icons, opening over the pages under the pointer (win/sidebar/sidebar_hover.cpp).
    bool sidebarOnHover = false;
    // The open sidebar's width, 0 for Apple's (win/sidebar/sidebar_width.cpp).
    int sidebarWidth = 0;
    // Freezes of Apple Music's window written to its log, with what Ampify was doing (win/ui/ui_watchdog.cpp). On by default.
    bool freezeLog = true;
    // Apple's search field and a back arrow in the strip at the top of the window (win/apple/topbar_search.cpp). Off by default.
    bool topbarSearch = false;
    // The full-screen player's lyrics lines above and below the sung one, kAllLines for all (win/lyrics/lyrics_window.cpp).
    int lyricsBefore = -1;
    int lyricsAfter = -1;
    // Word-by-word lyrics lit at the screen's pace rather than in Apple's steps (win/lyrics/lyrics_fill.cpp). On by default.
    bool lyricsFill = true;
    // That fill with a soft edge, as the iPhone app draws it, rather than Apple's crisp one (apple.lyricsFill = soft).
    // On by default since 1.6.5.
    bool lyricsSoftEdge = true;
    // Apple's effect on words sung long, except on Chinese and Japanese lines by default (win/lyrics/lyrics_emphasis.cpp).
    LyricsEmphasis lyricsEmphasis = LyricsEmphasis::Auto;
    // A click on an album of the library opens its track list in the grid (win/apple/album_expand.cpp). On by default since
    // 1.6.5.
    bool albumExpand = true;
    // That track list in the album's own colours, as iTunes 11 showed it (apple.albumClick = colors).
    bool albumColors = false;
    // Every row shows whether its song is in the library, as Apple does under the pointer (win/player/library_status.cpp).
    bool libraryStatusShown = false;
    // The buttons at the right of the playback bar, in the order chosen on the settings page (win/sidebar/user_order.cpp).
    std::vector<std::string> playbarOrder;
    // The playlists of the sidebar, by name (apple.order.playlists); empty: Apple's order (win/sidebar/playlist_order.cpp).
    std::vector<std::string> playlistOrder;
    // The entries Ampify adds under the sidebar's own, in the order chosen there too.
    std::vector<std::string> sidebarEntriesOrder;
};

// An unknown value reads as the default.
AppleTweaks ReadAppleTweaks(const Settings& settings);

// One choice of the card: its settings key, the i18n keys of its label and help, its options (stored value, i18n key
// of its text) and the value stored now.
struct TweakChoice {
    std::string key;
    std::string labelKey;
    std::string helpKey;
    std::vector<std::pair<std::string, std::string>> options;
    std::string value;
};
// The sections of Ampify's settings page that hold Apple Music's own behaviour: the window (top bar, Ampify's entry,
// long texts, closing, notifications, the library), the full-screen player, and the network and reliability fixes.
enum class TweakGroup { Window, Player, Reliability };
std::vector<TweakChoice> AppleTweakChoices(const std::filesystem::path& kit, TweakGroup group);

// New releases of Ampify (kit_update): installed on their own while Apple Music is closed, after a question, or never.
// The background launcher runs `ampify update --auto`, which follows this choice (src/cli/maintenance.cpp).
enum class KitUpdate { Auto, Ask, Off };
KitUpdate ReadKitUpdate(const Settings& settings);
TweakChoice KitUpdateChoice(const std::filesystem::path& kit);

// Where Ampify's own entry (the Marketplace's) stands: in the sidebar's list, or in its header next to Apple's "···"
// while the sidebar is open (win/ui/ui_service_sidebar.cpp). Folded, Apple hides the header: the entry stays in the list.
bool ReadEntryInHeader(const Settings& settings);
TweakChoice EntryChoice(const std::filesystem::path& kit);

// How much glass the themes may draw (theme.glass, read by the theme engine in theme/glass.hpp, which this library
// cannot include): full, balanced or eco.
TweakChoice GlassChoice(const std::filesystem::path& kit);

// Where the playback bar goes (apple.playbar): as the theme plans, or one place that wins over every theme.
TweakChoice PlaybarChoice(const std::filesystem::path& kit);

// How much of the bar the song takes (apple.songRoom), for every theme: the layouts read the variable song-scale.
TweakChoice SongRoomChoice(const std::filesystem::path& kit);

// The gap around the panels and their corners (apple.panelGap, apple.panelCorners), for every theme that draws them.
TweakChoice PanelGapChoice(const std::filesystem::path& kit);
TweakChoice PanelCornersChoice(const std::filesystem::path& kit);

// Whether the sidebar stays open or opens under the pointer (apple.sidebar), for every theme.
TweakChoice SidebarChoice(const std::filesystem::path& kit);

// How the sidebar's selection bar goes to the entry chosen (apple.sidebarSelection), for every theme.
TweakChoice SidebarSelectionChoice(const std::filesystem::path& kit);

// True when the card offers `value` for `key` (stored values, such as "auto" for kit_update).
bool IsAppleTweakValue(const std::string& key, const std::string& value);

// The values the card offers for `key`, joined as "a, b, c"; empty when the card has no such key.
std::string AppleTweakValues(const std::string& key);

// Writes one choice to settings.txt. Refused for a key or a value the card does not offer.
bool SetAppleTweak(const std::filesystem::path& kit, const std::string& key, const std::string& value, std::string& error);

}  // namespace ampify::uirender
