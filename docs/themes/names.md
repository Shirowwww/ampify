---
title: Element names
description: Stable CSS class names for the zones of Apple Music on Windows, such as .sidebar and .playbar.
---

# Element names

Style Apple Music's zones by short names, written as CSS classes.

```css
.sidebar { corner-radius: 10px; }
.card:hover { transform: scale(1.04); }
.playbar Button { color: #FFFFFF; }
```

- A class must start its part of a selector: `Grid.card` is refused.
- An unknown class drops the rule, with a line in the log.
- States work as on any element: `:hover`, `:active`, `:focus`, `:playing`, `:checked`, `:selected`, `:disabled`
  ([selectors](format.md#selectors)).
- For anything without a name, use `Type#Name` or `:nth-child`: `ampify devtools` lists them.

## Window

| Class | Zone |
|---|---|
| `.window` | The whole window, behind everything |
| `.titlebar` | Title bar strip on some pages. A `background` here blocks clicks on what it covers |
| `.titlebar-drag-area` | The area that drags the window |
| `.caption-buttons-cover` | Strip behind the window buttons, over the playback bar |
| `.modal` | Where some dialogs appear (see [Dialogs](#dialogs)) |
| `.focus-ring` | Outline of the control with keyboard focus |
| `.popup-scrim` | Layer behind an open menu. Painting it covers the window |
| `.info-bar` | Banners at the top and bottom |
| `.info-bar-icon` | A banner's icon |
| `.info-bar-title`, `.info-bar-message` | A banner's first line and text |
| `.info-bar-content` | Extra content of a banner |
| `.info-bar-close` | A banner's close button |
| `.scrollbar` | Scroll bars: `color` is the thin line, `:hover` colour the thumb, `background` the track |
| `.scrollbar-thumb`, `.scrollbar-track` | A scroll bar's thumb and track |
| `.scrollbar-arrow` | Its end arrows |

## Sidebar

| Class | Zone |
|---|---|
| `.sidebar` | The sidebar panel |
| `.navigation` | Holds the sidebar and the pages |
| `.sidebar-header` | Top, with the app name |
| `.sidebar-toggle` | The fold button |
| `.sidebar-toggle-area` | Its area in the folded sidebar |
| `.sidebar-column` | Icon column, all that shows when folded |
| `.sidebar-pin` | Pin button (`apple.sidebar = hover`). Ampify places it: `margin` does not hold |
| `.back-button` | Back button |
| `.app-name` | The "Music" title |
| `.search-area` | Around the search box |
| `.search-box` | The search box |
| `.search-suggestions` | Suggestions, in a popup |
| `.search-input` | The text field |
| `.search-placeholder` | Its hint |
| `.search-button`, `.search-clear` | Magnifier and clear buttons |
| `.more-button` | The "..." button (menu with Settings) |
| `.more-icon` | Its dots |
| `.topnav` | Buttons replacing the header in a narrow window |
| `.topbar-back` | Back arrow of the top strip (`apple.topbar = search`) |
| `.topbar-search` | Search box cell in the top strip (`apple.topbar = search`); `.search-area` is then empty |
| `.sidebar-scroll` | The scrolling list |
| `.sidebar-items` | Its items |
| `.sidebar-item` | One item: Home, Radio, a playlist |
| `.sidebar-item-artwork` | A pinned item's artwork frame |
| `.sidebar-item-image` | The picture in it |
| `.sidebar-subitems` | Items inside a playlist folder |
| `.sidebar-chevron` | A folder's arrow |
| `.sidebar-border` | Edge in high contrast |
| `.sidebar-selection` | Selected item's marker |
| `.sidebar-count` | Number badge |
| `.sidebar-play-button` | Play button over a pinned artwork |
| `.sidebar-footer` | Bottom, with account and Ampify entry |
| `.sidebar-footer-items` | Its items |
| `.sidebar-separator` | The line above it |
| `.sidebar-entry` | An entry Ampify adds. `width` and `padding` do not hold |
| `.sidebar-drag-indicator` | Drop line while dragging a pinned item |
| `.sidebar-footer-scroll` | Scrolling list at the bottom |
| `.account-picture` | Account picture |
| `.account-badge` | Badge on it |
| `.account-name` | Account name |

## Content and pages

| Class | Zone |
|---|---|
| `.main-column` | Everything right of the sidebar, on a light veil |
| `.content` | The panel holding the pages |
| `.content-background` | Its background layer |
| `.content-frame` | The frame showing pages |
| `.content-shadow` | Shadow along its edge |
| `.page-background` | Behind a page's list: video, coloured backdrop |
| `.page` | Any page |
| `.stacked-page` | Shelves, such as Home |
| `.list-page` | Album or playlist. A multi-disc album has `.section-shelf` and no `.track-list-item` |
| `.grid-page` | Grid of cards, such as Albums |
| `.side-by-side-page` | Two columns: Artists |
| `.table-page` | A table |
| `.section-page` | A single section ("See All") |
| `.tracklist-page` | A plain track list |
| `.songs-page` | Songs |
| `.settings-page` | Every settings page |
| `.settings-card` | A settings card, or row of the main page |
| `.page-top-spacer` | The 64 px gap at the top of pages and Settings |
| `.stacked-list` | List of Home and Search; its top padding does the same |
| `.stacked-page-header` | Header above the first shelf |
| `.page-scroll` | A page's vertical scroller |
| `.page-header` | Sticky title bar of a page |
| `.page-title` | Page title |
| `.loading` | Loading spinner |
| `.frost` | Frosted layer behind playback bar and headers |
| `.filter-box` | Library filter box |
| `.filter-button` | Opens it |
| `.sort-button` | Sort button on Songs |
| `.sticky-header-background` | Background of a sticky header |
| `.list-page-shelves` | Grey band of shelves under an album or playlist |
| `.list-header` | Column titles of Songs |

## Shelves and sections

| Class | Zone |
|---|---|
| `.section-header` | A section's header |
| `.section-grid` | Section of large tiles (top of Home) |
| `.section-single` | Section of large banners (top of New) |
| `.section-shelf` | Any shelf section on Home or New |
| `.shelf` | A row of cards that scrolls sideways |
| `.shelf-title` | Title row |
| `.shelf-title-link` | Title as a link |
| `.shelf-title-text` | Title text |
| `.shelf-subtitles` | Lines under the title |
| `.shelf-grid` | The cards |
| `.shelf-arrows` | Scroll arrows |
| `.shelf-arrow-left`, `.shelf-arrow-right` | Each arrow |

## Cards

| Class | Zone |
|---|---|
| `.card` | Square card: album, playlist, station |
| `.card-brick` | Wide card (Search categories) |
| `.card-wide` | Artwork on the left |
| `.card-track` | A song in a shelf |
| `.card-poster` | Large editorial tile; round it with the covers |
| `.card-poster-chin` | Band under its text: round as `0 0 r r` |
| `.card-play-button` | Play button on card hover |
| `.cover-play-button` | Play button over a cover |
| `.card-text-grid` | Text of a brick card |
| `.card-title`, `.card-subtitle` | Lines under a card |
| `.artwork` | All artworks except artists' |
| `.artist-artwork` | Artists' round pictures. Squared, the hover light stays round |
| `.artwork-shadow` | Shadow under artwork |
| `.explicit-badge` | "E" badge in lists |
| `.explicit-group` | "E" badge with favourite star |
| `.favorite-button`, `.favorite-icon` | The star and its icon |
| `.add-button` | Add to library |
| `.download-button`, `.downloaded-button`, `.download-progress` | Download, done, progress ring |
| `.library-status` | Add and download as a group |
| `.now-playing-indicator` | Bars on the song playing |

## Albums, playlists and songs

| Class | Zone |
|---|---|
| `.album-header` | Artwork, title and buttons |
| `.album-play-button`, `.album-shuffle-button` | Play and Shuffle |
| `.album-description` | Description |
| `.album-artist` | Artist link, blue by default |
| `.add-description-button` | Add a playlist description |
| `.share-button` | Share, on an album, a playlist or an artist |
| `.lossless-badge`, `.digital-master-badge` | Those two badges |
| `.audio-formats` | Formats at the end of the album's info line |
| `.motion-artwork` | Moving artwork |
| `.artist-picture` | Artist's picture |
| `.radio-play-button` | A station's play button |
| `.track-list` | The song list |
| `.track-row` | One song on an album or playlist |
| `.track-list-item` | The list row holding it (Apple's hover light is off) |
| `.track-play-button` | A song's play button |
| `.reactions-button` | A song's reactions button |
| `.suggested-songs` | Suggestions under a playlist |
| `.song-list` | The Songs table |
| `.song-row` | One of its rows |
| `.list-item` | Any list row; takes `hover-background`, `selected-background`. `:playing` marks the current song |

## Search

| Class | Zone |
|---|---|
| `.search-top-spacer` | The 64 px gap above the header |
| `.search-header` | Top of the page |
| `.search-scopes` | Scope buttons |
| `.search-scope` | One: Apple Music, Library, Store |
| `.search-status` | Status line ("No results") |
| `.search-top-result` | A top result tile |

## Full-screen and mini player

Both are separate windows: only rules that name them reach them (`.mini-lcd`, `MiniPlayerPage TextBlock`), never
`.playbar` or a bare `TextBlock`. `--mini-window: compact` in `:root` shrinks the mini player
([what themes can tell](layouts.md#what-snippets-and-extensions-read)). `.mini-player:hover` matches everywhere but in the 40 pixels at the
top, which are Windows' title bar. `ampify devtools` writes its tree to `inspector-mini.json` while it is open.

| Class | Zone |
|---|---|
| `.fullscreen-player` | Apple's full-screen player |
| `.fullscreen-background` | Animated background |
| `.fullscreen-artwork` | Large artwork |
| `.fullscreen-title`, `.fullscreen-artist` | Title and artist |
| `.fullscreen-transport` | Buttons, progress and volume |
| `.fullscreen-time` | Times |
| `.fullscreen-lyrics` | Lyrics column |
| `.fullscreen-exit` | Exit and close |
| `.fullscreen-volume`, `.fullscreen-airplay`, `.fullscreen-reactions`, `.fullscreen-audio-badge` | Volume, AirPlay, reactions, format |
| `.mini-player` | Apple's mini player |
| `.mini-player-background` | Animated background, absent from the album view |
| `.mini-lcd` | Song display |
| `.mini-player-lyrics`, `.mini-player-queue` | Lyrics and Up Next views |
| `.mini-player-volume` | Volume control |
| `.mini-artwork` | Artwork, top left |
| `.mini-title`, `.mini-artist`, `.mini-audio-badge` | Title, artist, format badge |
| `.mini-controls` | Bottom block |
| `.mini-scrubber`, `.mini-time` | Progress line and times |
| `.mini-transport` | Previous, play, next |
| `.mini-actions`, `.mini-panes-buttons` | Buttons left and right of them |
| `.mini-caption-buttons` | Window buttons, on hover |

## Playback bar

| Class | Zone |
|---|---|
| `.playbar` | The playback bar |
| `.playbar-controls` | First column: playback buttons |
| `.now-playing` | Second column: the song |
| `.playbar-extras` | Third column: lyrics, queue, AirPlay, volume |
| `.transport` | The buttons' control (`.transport AppBarButton`) |
| `.shuffle-button`, `.shuffle-dot` | Shuffle and its "on" dot |
| `.shuffle-icon`, `.repeat-icon`, `.airplay-icon` | Their glyphs |
| `.transport-icon` | Previous, play, next icons |
| `.previous-button`, `.play-button`, `.next-button` | Disabled, so no hover, until a song is loaded |
| `.repeat-button`, `.repeat-dot` | Repeat and its dot |
| `.lcd` | Song display |
| `.lcd-artwork` | Its artwork area |
| `.lcd-artwork-image`, `.lcd-placeholder` | Artwork, or placeholder |
| `.lcd-artwork-picture` | Picture inside the frame: `transform` it to zoom |
| `.lcd-artwork-hover` | Apple's hover layer |
| `.lcd-loading` | Loading line |
| `.panel-artwork` | The playing song's artwork in an extension's panel, such as Song panel |
| `.track-text` | Title and artist |
| `.track-lines`, `.track-line` | The two lines, each line |
| `.track-title`, `.track-artist` | Each of them |
| `.lcd-explicit-badge` | "E" badge. Hide with `opacity: 0; width: 0; margin: 0`, never `visibility` |
| `.scrubber` | Progress bar: `color` played, `background` rest, `.scrubber Thumb`. See [effects](effects.md#an-image-that-rides-the-progress-line) |
| `.current-time`, `.duration` | Time played, length |
| `.audio-badge` | Lossless or Dolby Atmos badge |
| `.live-badge`, `.autoplay-badge` | Live, Autoplay |
| `.apple-logo` | Logo when nothing plays |
| `.lcd-more-button` | Old name of `.more-button` |
| `.playbar-toggles` | Third column's buttons |
| `.lyrics-button`, `.queue-button`, `.airplay-button` | Lyrics, Up Next, AirPlay |
| `.volume`, `.volume-button` | Volume control, speaker button |
| `.volume-slider` | Slider in the flyout: `color` filled, `background` rest |
| `.volume-mute-button` | Mute |

Style the volume slider's thumb with `.volume-slider Thumb`, and its track thickness with the `height` of
`.volume-slider Rectangle#HorizontalTrackRect`.

## Flyouts, menus and tooltips

They open in popups: write `.flyout Slider`, as `.playbar .flyout` matches nothing.

| Class | Zone |
|---|---|
| `.flyout` | A flyout, such as volume |
| `.menu` | A menu and its submenus |
| `.menu-item` | A menu entry |
| `.menu-separator` | Line between groups |
| `.tooltip` | Tooltip |

## Dialogs

Dialogs are popups too: start the rule at the dialog (`.window .dialog` matches nothing). Ampify's own dialogs and those
of extensions answer to the same names as Apple's.

Without a rule, a dialog takes the theme's `SolidBackgroundFillColorBaseBrush` behind its buttons and its
`CardBackgroundFillColorDefaultBrush` behind the rest, when these colors are opaque.

| Class | Zone |
|---|---|
| `.dialog` | The box |
| `.dialog-scrim` | Veil behind it |
| `.dialog-title` | Title |
| `.dialog-body` | What is painted behind the title and the content |
| `.dialog-content` | Content |
| `.dialog-buttons` | Button row |
| `.dialog-primary`, `.dialog-secondary`, `.dialog-close` | Main, second and close buttons |
| `.dialog-checkbox` | A check box |

## Apple's other views

Named by type, so they match wherever Apple opens them. Reach their insides with `Type#Name`.

| Class | Zone |
|---|---|
| `.airplay-panel`, `.airplay-device` | AirPlay list, one device |
| `.audio-quality-flyout` | Audio quality choice |
| `.reactions-panel` | A song's reactions |
| `.equalizer`, `.eq-slider` | Equalizer and sliders |
| `.sound-enhance-slider` | Sound Enhancer slider |
| `.info-panel` | Info panel |
| `.activity-window`, `.activity-status-button` | Downloads window, an item's status |
| `.video-page` | Music video page |
| `.column-browser` | Library column view |
| `.breadcrumb`, `.rating` | Settings trail, star rating |

**Not confirmed on screen:** these views, `.mini-player-volume`, `.fullscreen-volume`, `.fullscreen-airplay`,
`.fullscreen-reactions` and `.fullscreen-audio-badge` may match nothing.

## Lyrics and queue

| Class | Zone |
|---|---|
| `.lyrics-panel` | Side panel for lyrics and Up Next. `horizontal-alignment` and `grid-column*` are refused; use `width: auto` |
| `.lyrics-panel-border` | Edge in high contrast |
| `.lyrics-panel-top-spacer` | The 64 px gap at its top |
| `.lyrics` | Lyrics view |
| `.lyrics-menu-button` | Its menu |
| `.lyrics-synced` | Synced lyrics |
| `.lyrics-lines` | Their lines and credits, without the menu button |
| `.lyrics-static` | Untimed lyrics |
| `.lyrics-message` | Nothing playing, loading, unavailable |
| `.lyrics-line` | One line; `:current` while sung |
| `.lyrics-line-button` | Its click target |
| `.lyrics-line-content` | Its content, faded by Apple |
| `.lyrics-words` | Sung text |
| `.lyrics-background-words` | Background vocals |
| `.lyrics-instrumental` | Instrumental dots |
| `.lyrics-footer` | Strip under the lyrics |
| `.lyrics-writers` | Credits |
| `.queue` | Up Next list |
| `.queue-clear` | "Clear" button |
| `.queue-autoplay` | Autoplay toggle (∞) |

## After an Apple Music update

Names were read on Apple Music 1.1792. To check them, save a few trees (`ampify devtools`), then run:

```
ampify theme names C:\trees\home.json C:\trees\album.json
```

It counts matches per class and exits with 1 if one finds nothing: fix its path in `src/core/theme/builtins.cpp`.
