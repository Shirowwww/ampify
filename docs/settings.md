---
title: All settings
description: Every key of Ampify's settings.txt, its values and its default.
---

# All settings

Most of these are in **Settings > Ampify**, where you should change them. This page is for scripts and the curious.

```
ampify config apple.playbar bottom    change one
ampify config apple.playbar           read it
```

They live in `%USERPROFILE%\Ampify\settings.txt`, one `key = value` per line. `ampify config` refuses an unknown key
or a wrong value. The default is in bold.

## Look

| Key | Values |
|---|---|
| `theme.active` | A theme's id; **empty** for Apple's look |
| `theme.scheme` | A color scheme, or `auto` to follow Windows' light or dark mode; **empty** for the theme's own |
| `theme.schedule` | `07:00=Light,19:00=Dark`: schemes by the clock |
| `theme.accent` | `FA2D48`, or `artwork` to follow the song; **empty** for the theme's own |
| `theme.glass` | **`full`**, `balanced` or `eco`: lighter effects for a laptop |
| `theme.parts.colors`, `.resources`, `.assets`, `.script` | **`1`**; `0` leaves out that part of the theme |
| `apple.playbar` | **`theme`**, `top`, `bottom` or `centred` (progress line under the buttons) |
| `apple.songRoom` | **`theme`**, `wider` or `widest`: room for the song on the bar |
| `apple.panelGap` | **`theme`**, `none`, `small`, `medium` or `large`: the space around a theme's floating panels |
| `apple.panelCorners` | **`theme`**, `square`, `slight`, `round` or `rounder`: the corners of those panels |
| `apple.topbar` | `search` puts the search field at the top of the window (needs the bar at the bottom); **`off`** |
| `ampify.entry` | **`sidebar`** or `header`: where the Marketplace's entry stands |

## Sidebar and lists

| Key | Values |
|---|---|
| `apple.sidebar` | **`open`**, or `hover` to fold it to icons until the pointer comes |
| `apple.sidebarWidth` | 180 to 480 pixels; **`0`** for Apple's. Dragging the edge sets it |
| `apple.sidebarSelection` | **`cross`** slides the selection bar, `apple` leaves Apple's |
| `apple.albumClick` | **`expand`** opens an album's songs in the grid, `colors` does it in the cover's colors, `page` opens the album's page |
| `apple.libraryStatus` | **`hover`** or `always`: the add and downloaded marks of a song |
| `apple.marquee` | **`hover`** scrolls a cut text under the pointer; `off` |
| `apple.order.playbar`, `.sidebarEntries`, `.playlists` | The order chosen on the settings page, names joined by `\|`, with a `\` before one that is part of a name |

## Full screen and lyrics

| Key | Values |
|---|---|
| `apple.fullscreen` | **`window`**, `replace` or `screen`: where the full-screen player opens |
| `apple.playerControls` | **`shown`** or `hidden`: its shuffle and repeat buttons |
| `apple.artwork` | **`sharp`** or `apple`: its cover |
| `apple.lyricsBefore`, `apple.lyricsAfter` | **`all`**, or `0`, `1`, `2`, `3`, `4`, `5` lines around the sung one |
| `apple.lyricsFill` | **`soft`**, `smooth` or `apple`: how words light up |
| `apple.lyricsEmphasis` | **`auto`**, `always` or `never`: the glow on long words |

## Behaviour

| Key | Values |
|---|---|
| `language` | `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it`, `ko`; **empty** follows Windows |
| `apple.close` | **`quit`**, or `tray` to keep playing in the notification area |
| `app_launch_flags` | Arguments `ampify launch` gives to Apple Music |

## Network and reliability

These apply at the next start of Apple Music.

| Key | Values |
|---|---|
| `apple.network` | **`ipv4-first`** or `system`: which address of a server is tried first |
| `apple.proxy` | **`system`**, or `no-autodetect` to skip Windows' slow proxy detection. A company network may need it |
| `apple.watchdog` | **`on`** logs each freeze of Apple Music and slow network call; `off` |
| `apple.orphanAgent` | **`on`** ends a library agent left by a crash; `off` |
| `apple.licenceFile` | **`on`** starts a new [licence file](troubleshooting.md#the-first-song-goes-silent-for-a-few-seconds) once it passes 10 MB; `off` |

## Extensions and sound

| Key | Values |
|---|---|
| `extensions.<id>.enabled`, `apps.<id>.enabled`, `snippets.<id>.enabled` | `1` or **`0`** |
| `extensions.<id>.<key>`, `themes.<id>.<key>`, `snippets.<id>.<key>` | The settings an element declares |
| `expose_api` | **`1`**; `0` starts no extension at all |
| `apple.atmos.<output>` | **`apple`** or `stereo`: Dolby Atmos songs on that audio output, one line per output |
| `audio.maxGainDb` | 0 to 12, **`6`**: the most gain an extension may add |
| `player.apple` | **`1`**; `0` reads the song from Windows' media controls only |
| `player.appleCommands` | `1` sends play and next to Apple's player first; **`0`** |
| `discord.enabled`, `tray.enabled` | `1` or **`0`**. Turned on with an extension that needs them |
| `remote.enabled`, `remote.port`, `remote.token` | The [local remote](extensions/api-services.md#local-remote): **`0`**, **`8974`**, made when turned on |
| `midi.enabled`, `midi.device`, `midi.map` | A [MIDI controller](extensions/api-services.md#midi): **`0`**, **`0`**, `note:60=next;cc:7=gain` |

## Updates and tools

| Key | Values |
|---|---|
| `kit_update` | **`auto`**, `ask` or `off` ([updates](updates.md#updates)) |
| `check_kit_update` | `1`: some commands mention a new version; **`0`** |
| `catalog.url` | Another catalog, `https://` or `file://` |
| `theme.live_reload` | **`1`** applies a theme again when its files change |
| `theme.inspect` | `1` saves the interface tree once; **`0`** |
| `xaml.watcher` | **`0`**. `1` styles new elements sooner, but slows a long session |

## Hide or reorder the sidebar by hand

The settings page writes `sidebar.json`; you can edit it. `home.json` does the same for the home page.

```json
{
  "version": 1,
  "reorder": true,
  "items": [
    {"name": "Sidebar_Radio", "hidden": false},
    {"name": "Sidebar_New", "hidden": true}
  ]
}
```

With `"reorder": true`, list every entry: the list gives the order.

## Where your files live

Everything is in `%USERPROFILE%\Ampify`. Ampify never changes Apple Music's programs. It only renames its
licence file once it is past 10 MB ([why](troubleshooting.md#the-first-song-goes-silent-for-a-few-seconds)), and a setting turns that off.

| What | Where |
|---|---|
| Settings | `settings.txt`, `sidebar.json`, `home.json` |
| Themes, snippets, extensions, apps | `themes\`, `snippets\`, `extensions\`, `apps\` |
| What an extension saved | `storage\`, `output\` |
| Logs and reports | `logs\`, `reports\` |
| Backups and settings profiles | `backups\`, `profiles\` |
| Can be downloaded again | `cache\`, `downloads\`, `updates\`, `sing\` |
