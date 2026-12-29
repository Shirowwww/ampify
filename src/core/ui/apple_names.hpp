#pragma once

// The names Apple Music gives the elements and classes of its interface that Ampify looks for in more than one file,
// by place of the window. `apple_ui::kX` is the narrow text (the portable tree), `apple_ui::wide::kX` the same for
// XAML.

#define AMPIFY_APPLE_NAME(id, text)            \
    inline constexpr char id[] = text;         \
    namespace wide {                           \
    inline constexpr wchar_t id[] = L"" text;  \
    }

namespace ampify::apple_ui {

// Play bar
AMPIFY_APPLE_NAME(kPlayBar, "TransportBar")
AMPIFY_APPLE_NAME(kSongDisplay, "LCD")  // the song playing; a grid inside bears the same name
AMPIFY_APPLE_NAME(kSongDisplayArtwork, "ThumbnailHoverGrid")
AMPIFY_APPLE_NAME(kArtistTicker, "ArtistTitleTickerTape")  // the "Artist - Album" line
AMPIFY_APPLE_NAME(kTickerText, "ScrollingText")
AMPIFY_APPLE_NAME(kToggleButtons, "NowPlayingToggleButtons")  // volume, AirPlay, lyrics, queue
AMPIFY_APPLE_NAME(kVolume, "VolumeControl")
AMPIFY_APPLE_NAME(kTransport, "TransportControl")  // previous, play, next
AMPIFY_APPLE_NAME(kScrubber, "ScrubberControl")    // the progress line
AMPIFY_APPLE_NAME(kScrubberClass, "AMP.UI.Controls.ScrubberControl")
AMPIFY_APPLE_NAME(kScrubberTrack, "HorizontalTrackRect")      // in the line's template
AMPIFY_APPLE_NAME(kScrubberPlayed, "HorizontalDecreaseRect")  // the line's part played, in the same

// Full-screen player and mini player
AMPIFY_APPLE_NAME(kTransportRow, "TransportGrid")  // the volume, the transport and the lyrics button
AMPIFY_APPLE_NAME(kExitFullScreen, "ExitFullScreenButton")
AMPIFY_APPLE_NAME(kFullScreenView, "FullScreenPlayerView")  // a class name, not an element's
AMPIFY_APPLE_NAME(kMiniAlbumCover, "blurControl")  // the cover behind the mini player's album view
AMPIFY_APPLE_NAME(kMiniAlbumBand, "AlbumViewContentBackground")  // behind that view's controls, collapsed elsewhere

// Artwork, wherever one shows
AMPIFY_APPLE_NAME(kArtwork, "ActualArtwork")        // Apple's ArtworkImage
AMPIFY_APPLE_NAME(kArtworkPicture, "StaticArtwork")  // the Image inside it

// Lyrics
AMPIFY_APPLE_NAME(kLyricsFooter, "TimeBasedLyricsFooter")  // the writers' credits
AMPIFY_APPLE_NAME(kLyricsViewClass, "AMP.UI.Views.KaraokeLyricsView")
AMPIFY_APPLE_NAME(kLyricsLineClass, "AMP.UI.Views.KaraokeLyricsLine")

// Sidebar
AMPIFY_APPLE_NAME(kNavigation, "NavView")
AMPIFY_APPLE_NAME(kSidebarSplit, "RootSplitView")
AMPIFY_APPLE_NAME(kSidebarPane, "PaneRoot")
AMPIFY_APPLE_NAME(kSidebarColumn, "PaneContentGrid")  // the pane's header, search box and list
AMPIFY_APPLE_NAME(kSidebarHeader, "PaneHeaderGrid")
AMPIFY_APPLE_NAME(kSidebarTitle, "AppName")
AMPIFY_APPLE_NAME(kSidebarBack, "NavigationViewBackButton")
AMPIFY_APPLE_NAME(kSidebarList, "MenuItemsHost")
AMPIFY_APPLE_NAME(kSidebarMore, "MoreButton")
AMPIFY_APPLE_NAME(kSelectionBar, "SelectionIndicator")
AMPIFY_APPLE_NAME(kPlaylistsGroupId, "Sidebar_Header_Playlists")  // an automation id, not a name

// Track lists
AMPIFY_APPLE_NAME(kPlayingIndicator, "NowPlayingIndicator")  // the bars of the row playing

// Pages
AMPIFY_APPLE_NAME(kPagesSplit, "ContentSplitView")  // the pages and the right pane (lyrics, Up Next, panels)
AMPIFY_APPLE_NAME(kPagesRoot, "ContentRoot")
AMPIFY_APPLE_NAME(kPagesFrame, "ContentFrame")
AMPIFY_APPLE_NAME(kDialogScroller, "ContentScrollViewer")  // of a ContentDialog's template
AMPIFY_APPLE_NAME(kPlaybackSettingsPage, "PlaybackSettingsPage")  // a class name, not an element's

}  // namespace ampify::apple_ui

#undef AMPIFY_APPLE_NAME
