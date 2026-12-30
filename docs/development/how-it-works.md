---
title: How Ampify works
description: How Ampify loads into Apple Music for Windows, applies themes and runs extensions without changing Apple's files.
---

# How Ampify works

A small launcher loads a library, the kernel, into Apple Music. The kernel changes the interface while the app runs.
Apple's files are never touched, and removing a theme puts each value back.

| Piece | Role | Source |
|---|---|---|
| `ampify_launcher.exe` | Loads the kernel into Apple Music | `src/launcher/` |
| `ampify_kernel.dll` | Themes, extensions, Ampify's own interface | `src/kernel/`, `src/core/`, `src/win/` |
| `ampify.exe` | The command line | `src/cli/` |
| `ampify_setup.exe` | Installer and uninstaller | `src/setup/` |

Apple Music runs as two processes, and the kernel loads in both:

| Process | What it does |
|---|---|
| `AppleMusic.exe` | The interface (XAML) |
| `AMPLibraryAgent.exe` | Library, playback, downloads, DRM. Starts at the first playback and outlives the app |

An element runs in the processes its manifest names (`processes`, `ui` by default).

## The launcher

`ampify_launcher.exe --register` asks Windows to run the launcher for each new Apple Music process
(`IPackageDebugSettings::EnableDebugging`, per user, no administrator). Windows creates the process suspended, and the
launcher (`--attach`):

1. checks safe mode and the exports of `AVFoundationCF.dll`;
2. loads the kernel into `AppleMusic.exe`, then resumes it;
3. resumes `AMPLibraryAgent.exe` first and loads the kernel 8 seconds later, or the library does not load;
4. writes `logs\attach.log` and exits.

The registration lives under `HKCU\Software\Classes\PackagesDebug\<package full name>` and belongs to one Apple Music
version; the next sign-in sets it again, and so does the launcher a minute after Apple Music closes. If it names a
missing launcher, Apple Music cannot start at all, so uninstall and `ampify restore` remove it first.

When Windows refuses the registration, a resident launcher (`--background`) watches for `AppleMusic.exe` and injects
it. `ampify launch` does the same once and starts Apple Music.

At sign-in, and a minute after Apple Music closes, `ampify update --auto` runs too (see
[Updates](../updates.md#updates)). Only the installed copy updates itself.

## Versions and safe mode

Ampify loads on any Apple Music version whose `AVFoundationCF.dll` exports the names listed in `facts/apple.json`. The
list of tested versions there, plus `versions.txt` from `ampify versions update`, only says whether a version is
"tested" or "not tested yet". The bench build counts them all as tested.

A launch is healthy once the app has run for 8 seconds with its window responding, or once it closes normally before
that. After two unhealthy launches in a row, Apple Music starts without the kernel (`src/core/kit/safe_mode.*`,
`unhealthy_launches` in `state.txt`).

## The kernel

On load it reads `settings.txt`, opens `logs\AppleMusic.log` or `logs\AMPLibraryAgent.log`, checks safe mode and the
exports, then starts JavaScript and the services that are on. Every 500 ms it re-reads `settings.txt` and `reload.txt`
to start, stop or restart an element.

- The data folder is `%USERPROFILE%\Ampify`: under AppData, MSIX redirects Apple Music's writes, and the launcher and
  kernel would see different files.
- Several processes write `settings.txt` and `state.txt`. Change them through `Settings::UpdateFile` only.
- Every hook goes through `src/core/kit/drm_guard.cpp`: protected modules are never touched.

Before anything connects, both processes install the network fixes that are on
(`src/win/system/network_fix.cpp`):

| Setting | Effect |
|---|---|
| `apple.network = ipv4-first` (default) | IPv4 addresses come first |
| `apple.proxy = no-autodetect` | Skips Windows' proxy auto-detection (off by default) |
| `apple.watchdog = on` | Logs slow lookups and memory growth |

`AppleMusic.log` and `ampify doctor` name running programs known to crash Apple Music.

## The interface thread

- `Window::Current()` is null. The kernel asks `AMP.Utils.dll` for `"MainWindow"`, `"MiniPlayerWindow"` or
  `"FullScreenPlayerWindow"`, and retries until the window exists.
- All XAML work goes through `window.DispatcherQueue().TryEnqueue(...)`.
- After `Window.Closed`, nothing touches XAML; XAML objects are released on the UI thread.
- Page changes are followed with WinEvent hooks, XAML events and a pass every 5 seconds.

Work that only shows on screen stops while nothing is seen (window hidden, minimized or covered), through
`InterfacePresence()` (`src/core/player/presence.hpp`): use `SeenTimer` or `SeenListener`. Sound, JavaScript elements
and theme passes do not depend on it.

## Ampify's own interface

Extensions describe interfaces as trees of nodes, drawn with WinUI controls (`src/win/ui_renderer*.cpp`,
`src/core/ui_render/`).

| Place | How it is shown |
|---|---|
| Panels | A 380 px column on the right, in a popup (Apple Music removes unknown children from its page) |
| Dialogs | A native dialog, one at a time |
| Full-screen view | A popup over the whole window, closed by its button or Escape |
| App pages | Over the content, with a header and Apple's page transitions |
| Playback bar buttons | In `StackPanel#NowPlayingToggleButtons` |
| Sidebar entries | A panel in place of the sidebar's footer: adding to Apple's own list crashed it |
| Settings page | `/ampify/settings`, opened from Apple's Settings or the Marketplace |

The settings page is in `src/win/ui/ui_service_settings*.cpp`.

- A new row is one `AddSettingsRow` call, so the search finds it.
- Animations go through `src/win/ui/ui_motion.hpp`, which honours Windows' "animation effects" setting.
- Colours come from theme resources, so themes recolour the page.

Some `apple.*` settings change Apple Music itself:

| Setting | What the kernel does |
|---|---|
| `apple.close = tray` | Hides the window behind a notification-area icon |
| `apple.fullscreen` | Places Apple's full-screen player window |

## The theme engine

1. **Sources**: the theme, each enabled snippet (alphabetical), then `sidebar.json` and `home.json`.
2. **Rules**: stable names and `@import "ampify:<layout>"` are expanded (`src/core/theme/builtins.cpp`).
3. **Cascade**: `!important`, then source, specificity, place in the file. Spicetify colors sit below any `user.css`
   rule.
4. **Apply**: on the UI thread, each original value is read, then replaced. A pass runs when something new shows, and
   every 3 seconds.
5. **Restore**: originals go back in reverse order.

After a resource change, the engine flips light and dark mode and back, or `{ThemeResource}` is not re-read.
`transition` and `animation` use XAML's composition animations.

The engine is in `src/core/theme/`, portable and tested on Linux. `src/win/theme/theme_service.cpp` and
`src/win/xaml/xaml_backend.cpp` connect it to WinUI.

## JavaScript and the Marketplace

Each element gets its own [quickjs-ng](https://github.com/quickjs-ng/quickjs) instance (`vendor/quickjs/`) and a global
`Ampify` object. `Ampify.React` produces the same node trees. Elements ship no DLL: native features stay in the kernel.

The Marketplace (`apps/marketplace`) reads `ampify market --json` and acts through `Ampify.kit.run`. Only it holds the
`kit.manage` permission, limited to a few `ampify` commands.

## Built-in extensions

| Extension | What it does |
|---|---|
| Now Playing (`extensions/now-playing`) | Opens Apple's full-screen player and places it as `apple.fullscreen` says |
| Song panel (`extensions/song-panel`) | A side column about the current song |
| Playback guard (`extensions/playback-guard`) | Restarts a song that freezes (seen with Lossless Audio on 1.1792) |
| Atmos leveler (`extensions/atmos-leveler/`, `src/win/audio/`) | Brings Dolby Atmos songs to the loudness of stereo ones |

The leveler measures loudness (BS.1770) per song and keeps it in `atmos-levels.txt`: a song heard for the first time
gets its own level from the next play. It pauses while AMExclusive holds the output. Limits are in
`extensions/atmos-leveler/leveler.hpp`.
