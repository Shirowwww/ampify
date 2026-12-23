#if defined(AMPIFY_WITH_XAML)

#include "apple_tweak.hpp"

#include "../artwork/artwork_passthrough.hpp"
#include "lcd_links.hpp"
#include "playing_bars.hpp"
#include "../lyrics/lyrics_window.hpp"
#include "../theme/mix_glow.hpp"
#include "../sidebar/playlist_order.hpp"
#include "../system/notifications.hpp"
#include "../player/player_controls.hpp"
#include "../theme/scroll_stop.hpp"
#include "../theme/selection_pill.hpp"
#include "../artwork/sharp_artwork.hpp"
#include "../sidebar/drop_highlight.hpp"
#include "../sidebar/sidebar_hover.hpp"
#include "../sidebar/sidebar_width.hpp"
#include "../theme/text_marquee.hpp"
#include "topbar_search.hpp"
#include "../sidebar/user_order.hpp"
#include "../lyrics/lyrics_emphasis.hpp"
#include "../lyrics/lyrics_fill.hpp"
#include "album_expand.hpp"
#include "../player/library_status.hpp"
#include "../../core/base/journal.hpp"

namespace ampify::win {

namespace {

struct AppleTweak {
    // Takes the tweak's value from the settings; nullptr for a tweak without a setting.
    void (*apply)(const uirender::AppleTweaks& tweaks, Journal& journal);
    // Puts the tweak back in place in the main window; nullptr for a tweak followed elsewhere (the notification hook,
    // the full-screen player's buttons and cover, which apple_player.cpp follows while that window is open).
    void (*keep)(Journal& journal) noexcept;
};

// The order is the one of the keeps: the sidebar folds Apple's NavigationView first, and the top bar then takes the
// search field out of the folded pane's ClosedCompact state, which the fold has put in place (topbar_search.cpp).
constexpr AppleTweak kTweaks[] = {
    {nullptr, KeepBarArtworkJournal},
    {nullptr, KeepDisplayLinks},
    {nullptr, KeepDropHighlight},
    {nullptr, KeepMixGlow},
    {nullptr, KeepPlayingBars},
    {nullptr, KeepScrollStop},
    {[](const uirender::AppleTweaks& t, Journal&) { SetSidebarPill(t.sidebarSelectionCrosses); }, KeepSidebarPill},
    {[](const uirender::AppleTweaks& t, Journal&) { SetTextMarquee(t.textMarquee); }, KeepTextMarquee},
    {[](const uirender::AppleTweaks& t, Journal&) { SetSidebarOnHover(t.sidebarOnHover); }, KeepSidebarOnHover},
    {[](const uirender::AppleTweaks& t, Journal&) { SetSidebarWidth(t.sidebarWidth); }, KeepSidebarWidth},
    {[](const uirender::AppleTweaks& t, Journal&) { SetTopbarSearch(t.topbarSearch); }, KeepTopbarSearch},
    {[](const uirender::AppleTweaks& t, Journal& journal) { SetNotificationRule(t.notifications, journal); }, nullptr},
    {[](const uirender::AppleTweaks& t, Journal&) { SetPlayerControlsShown(t.playerControls); }, nullptr},
    {[](const uirender::AppleTweaks& t, Journal&) { SetSharpArtwork(t.sharpArtwork); }, nullptr},
    {[](const uirender::AppleTweaks& t, Journal&) { SetLyricsWindow(t.lyricsBefore, t.lyricsAfter); }, nullptr},
    {[](const uirender::AppleTweaks& t, Journal&) { SetLyricsFill(t.lyricsFill, t.lyricsSoftEdge); }, KeepLyricsFill},
    {[](const uirender::AppleTweaks& t, Journal&) { SetLyricsEmphasis(t.lyricsEmphasis); }, nullptr},
    {[](const uirender::AppleTweaks& t, Journal&) { SetAlbumExpand(t.albumExpand, t.albumColors); }, KeepAlbumExpand},
    {[](const uirender::AppleTweaks& t, Journal&) { SetLibraryStatusShown(t.libraryStatusShown); }, KeepLibraryStatus},
    {[](const uirender::AppleTweaks& t, Journal&) { SetPlaybarOrder(t.playbarOrder); },
     [](Journal&) noexcept { KeepPlaybarOrder(); }},
    {[](const uirender::AppleTweaks& t, Journal&) { SetSidebarAddedOrder(t.sidebarEntriesOrder); },
     [](Journal&) noexcept { KeepSidebarAddedOrder(); }},
    {[](const uirender::AppleTweaks& t, Journal&) { SetPlaylistOrder(t.playlistOrder); },
     [](Journal&) noexcept { KeepPlaylistOrder(); }},
};

}  // namespace

void ApplyAppleTweaks(const uirender::AppleTweaks& tweaks, Journal& journal) {
    for (const AppleTweak& tweak : kTweaks) {
        if (tweak.apply) tweak.apply(tweaks, journal);
    }
}

void KeepAppleTweaks(Journal& journal) noexcept {
    for (const AppleTweak& tweak : kTweaks) {
        if (tweak.keep) tweak.keep(journal);
    }
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
