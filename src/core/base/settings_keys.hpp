#pragma once

// The names of the keys of settings.txt, apart from what each holds (settings_catalog.hpp).

namespace ampify {

inline constexpr char kThemeActiveKey[] = "theme.active";
inline constexpr char kThemeSchemeKey[] = "theme.scheme";
inline constexpr char kThemeScheduleKey[] = "theme.schedule";
inline constexpr char kThemeAccentKey[] = "theme.accent";
inline constexpr char kThemeScriptKey[] = "theme.parts.script";
inline constexpr char kThemeColorsKey[] = "theme.parts.colors";
inline constexpr char kThemeResourcesKey[] = "theme.parts.resources";
inline constexpr char kThemeAssetsKey[] = "theme.parts.assets";
inline constexpr char kLiveReloadKey[] = "theme.live_reload";
inline constexpr char kInspectKey[] = "theme.inspect";
inline constexpr char kXamlWatcherKey[] = "xaml.watcher";
inline constexpr char kCheckKitUpdateKey[] = "check_kit_update";
inline constexpr char kExposeApiKey[] = "expose_api";
inline constexpr char kPlayerAppleKey[] = "player.apple";
inline constexpr char kPlayerAppleCommandsKey[] = "player.appleCommands";
inline constexpr char kDiscordKey[] = "discord.enabled";
inline constexpr char kTrayKey[] = "tray.enabled";
inline constexpr char kRemoteKey[] = "remote.enabled";
inline constexpr char kRemotePortKey[] = "remote.port";
inline constexpr char kRemoteTokenKey[] = "remote.token";
inline constexpr char kMidiKey[] = "midi.enabled";
inline constexpr char kMidiDeviceKey[] = "midi.device";
inline constexpr char kGainCeilingSetting[] = "audio.maxGainDb";
inline constexpr char kPlayerModeKey[] = "apple.fullscreen";
inline constexpr char kPlayerControlsKey[] = "apple.playerControls";
inline constexpr char kCloseKey[] = "apple.close";
inline constexpr char kNetworkKey[] = "apple.network";
inline constexpr char kProxyKey[] = "apple.proxy";
inline constexpr char kArtworkKey[] = "apple.artwork";
inline constexpr char kMarqueeKey[] = "apple.marquee";
inline constexpr char kSidebarKey[] = "apple.sidebar";
// The sidebar's selection bar: over the entries between, to the one chosen, or as Apple moves it
// (win/theme/selection_pill.cpp).
inline constexpr char kSidebarSelectionKey[] = "apple.sidebarSelection";
// The open sidebar's width, as dragged at its right edge; empty or 0 for Apple's (core/ui/sidebar_width.hpp,
// win/sidebar/sidebar_width.cpp).
inline constexpr char kSidebarWidthKey[] = "apple.sidebarWidth";
inline constexpr char kFreezeLogKey[] = "apple.watchdog";
inline constexpr char kOrphanAgentKey[] = "apple.orphanAgent";
inline constexpr char kLicenceFileKey[] = "apple.licenceFile";
inline constexpr char kTopbarKey[] = "apple.topbar";
inline constexpr char kPlaybarKey[] = "apple.playbar";
// The song's room on the playback bar, for every theme: theme (as it plans), wider or widest (theme.cpp, song-scale).
inline constexpr char kSongRoomKey[] = "apple.songRoom";
// The gap around the panels and their corners, for every theme that draws floating panels: theme (as it plans), or a
// size (theme.cpp, the variables gap and panel-radius).
inline constexpr char kPanelGapKey[] = "apple.panelGap";
inline constexpr char kPanelCornersKey[] = "apple.panelCorners";
// The order of the buttons at the right of the playback bar, keys joined by '|' (the sidebar's is sidebar.json)
// (core/ui/user_order.hpp, win/sidebar/user_order.cpp); empty for Apple's.
inline constexpr char kPlaybarOrderKey[] = "apple.order.playbar";
inline constexpr char kSidebarEntriesOrderKey[] = "apple.order.sidebarEntries";
// The playlists under Playlists in the sidebar, by name (win/sidebar/playlist_order.cpp).
inline constexpr char kPlaylistOrderKey[] = "apple.order.playlists";
// The full-screen player's lyrics lines kept above and below the sung one: "all", or 0 to 5 (win/lyrics/lyrics_window.cpp).
inline constexpr char kLyricsBeforeKey[] = "apple.lyricsBefore";
inline constexpr char kLyricsAfterKey[] = "apple.lyricsAfter";
// Word-by-word lyrics lit smoothly with Apple's crisp edge (smooth), smoothly with a soft edge (soft) or in Apple's own
// steps (apple) (win/lyrics/lyrics_fill.cpp, issue #5).
inline constexpr char kLyricsFillKey[] = "apple.lyricsFill";
// Apple's growing, glowing words sung long: kept except on Chinese and Japanese lines (auto), kept (always) or never
// shown (never) (core/ui/lyrics_emphasis.hpp, win/lyrics/lyrics_emphasis.cpp, issue #16).
inline constexpr char kLyricsEmphasisKey[] = "apple.lyricsEmphasis";
// A click on an album of the library opens its page (page) or its track list in the grid, as iTunes did (expand)
// (win/apple/album_expand.cpp, issue #7).
inline constexpr char kAlbumClickKey[] = "apple.albumClick";
// The add, download and downloaded marks of a song's row: under the pointer, as Apple shows them (hover), or on every
// row, to see at a glance which songs of an artist or a list are in the library (always) (win/player/library_status.cpp).
inline constexpr char kLibraryStatusKey[] = "apple.libraryStatus";
// One key per audio output, named by audio::OutputKey: Dolby Atmos songs as Apple Music plays them (apple) or in stereo
// (stereo) on that output (core/audio/stereo_outputs.hpp, issue #52).
inline constexpr char kAtmosOutputFamily[] = "apple.atmos.";
inline constexpr char kAtmosOutputStereo[] = "stereo";
inline constexpr char kKitUpdateKey[] = "kit_update";
inline constexpr char kEntryKey[] = "ampify.entry";
inline constexpr char kCatalogUrlKey[] = "catalog.url";
inline constexpr char kMidiMapKey[] = "midi.map";
inline constexpr char kLanguageKey[] = "language";
inline constexpr char kGlassChoiceKey[] = "theme.glass";

}  // namespace ampify
