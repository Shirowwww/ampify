---
title: API basics
description: How Ampify extensions run, what they may do, where they keep settings, and how to read their errors.
---

# API basics

Extensions, apps and theme scripts are JavaScript that talks to Apple Music through the `Ampify` object.
New here? Start with [Your first extension](guide.md).

```js
Ampify.log("Ampify " + Ampify.version);
Ampify.onStop(() => Ampify.log("bye"));
```

| Page | What it covers |
|---|---|
| [Player](api-player.md) | The song, commands, queue, lyrics, analysis, library, playlists |
| [Interface](api-interface.md) | Buttons, menus, panels, pages, full screen, React |
| [Audio](api-audio.md) | Levels, equalizer, Sing |
| [AutoMix](api-automix.md) | Mixing one song into the next |
| [Services](api-services.md) | Web requests, notifications, Discord, AirPlay and more |

Signatures are also in `ampify.d.ts`, written by `ampify types`.

## Processes

Apple Music runs as two processes. The manifest's `processes` picks one or both; `Ampify.process` says which one runs.

| Value | Process | What runs there |
|---|---|---|
| `ui` (default) | `AppleMusic.exe` | The interface and the player |
| `engine` | `AMPLibraryAgent.exe` | Sound, MIDI, the local remote |

An element in both runs twice. Let only one of them write its storage.

## Life cycle

Elements live in `extensions`, `apps` and `themes` under `%USERPROFILE%\Ampify`. A folder without `manifest.json`, or
starting with a dot, is ignored.

- An element starts when it is switched on. Community elements start off.
- A theme's `main.js` runs while the theme is active and its `theme.parts.script` setting is on.
- On stop, the functions given to `Ampify.onStop(fn)` run, last one first.
- `ampify` starts, stops and restarts elements without restarting Apple Music ([command line](../cli.md#themes-extensions-and-apps)).

| State | Meaning |
|---|---|
| `Off` | Switched off |
| `Running` | Started |
| `Failed` | A bad manifest or an error at start; the others go on |
| `Blocked` | On, but Ampify is in safe mode or this Apple Music version lacks something |

An app and an extension may share an id: they are then [linked](api-services.md#app-and-extension-link).

## Several files: ES modules

*Preview.* With `"type": "module"` in the manifest, `main.js` can import other files of its folder.

```js
import { format } from "./lib/text.js";
```

- Relative paths only, inside the folder: no bare names, absolute paths, `\` or `:`.
- Names use letters, digits, `.`, `_`, `-`, with no leading dot. `.js` and `.mjs` only, 1 MB each, no symbolic links.
- A refused import throws a `ReferenceError` starting with "import refused".
- A classic script can use `import("./x.js")` under the same rules. Modules share the element's permissions.

## Permissions

Declare them in the manifest; the user sees them before switching the element on. A call without its permission throws
`PermissionDenied` and does nothing.

No permission is needed for `Ampify.log`, `onStop`, `config`, `uri`, `locale`, `i18n`, `icons`, `crypto`, `color`
(except `color.playing`), `fonts`, `picture.draw`, `link` and `remote`, nor for a theme's own `artwork`.

| Permission | What it gives | Status |
|---|---|---|
| `storage` | `Ampify.storage` and `Ampify.cache` | Stable |
| `notifications` | `Ampify.notify` | Stable |
| `player.read` | State, events, lyrics, queue, artwork, the beat, `audio.volume`, `library.artwork` | Stable |
| `player.control` | Playback commands, volume, queue changes | Stable |
| `library.read` | `Ampify.library`, and reading and opening playlists | Preview |
| `library.write` | Making playlists, and changing those the element made | Preview |
| `audio.analyze` | Spectrum, levels, tempo, loudness | Preview |
| `audio.gain` | `Ampify.audio.setGainDb` | Preview |
| `audio.eq` | A 10-band equalizer | Preview |
| `audio.sing` | `Ampify.audio.sing` | Preview |
| `audio.mix` | `Ampify.automix` | Preview |
| `ui.topbar`, `ui.playbar`, `ui.sidebar`, `ui.menu`, `ui.popup` | Buttons, entries, dialogs | Stable |
| `ui.page` | App pages and navigation | Stable |
| `ui.fullscreen` | A full-window view, Apple's full-screen and mini players | Stable |
| `ui.panel`, `ui.window` | A side panel, a secondary window | Preview |
| `ui.keyboard` | Shortcuts | Preview |
| `ui.tray` | Entries in the notification-area icon's menu (setting `tray.enabled`) | Preview |
| `clipboard.write`, `clipboard.read` | Copy text and pictures, paste text | Preview |
| `network:<host>` | `Ampify.http` to that host, and its pictures in an `image`, over https | Stable |
| `ipc.discord` | Discord presence (setting `discord.enabled`) | Preview |
| `midi.input` | A MIDI controller (setting `midi.enabled`) | Preview |
| `airplay.control` | `Ampify.airplay`: HomePods and Apple TVs | Preview |
| `spotify.control` | `Ampify.spotify`: the Spotify app of this PC | Preview |
| `fs.output` | Text files and pictures in `output\<id>\` | Preview |
| `fs.open` | The text of a file the user picks | Preview |
| `services.read` | Reserved: accepted, but nothing uses it | Reserved |
| `kit.manage` | Runs `ampify.exe`. Marketplace only | Internal |

Discord, the tray icon and MIDI are off by default. Switching on an element that needs one turns it on, and it stays on
afterwards.

## Base

```js
Ampify.version          // Ampify's version
Ampify.kitApi           // API version, "1.0"
Ampify.process          // "ui" or "engine"
Ampify.appVersion       // Apple Music's version, "" when unknown (preview)
Ampify.locale           // the app's locale, such as "en-US"
Ampify.storefront       // the Apple Music store of the user's country, such as "ph" (since 1.9.8)
Ampify.activeTheme()    // id of the theme in use, or null; it can change
Ampify.log(message)     // writes to the log, with the element's id
Ampify.onStop(fn)       // fn runs when the element stops
Ampify.ready            // a promise, resolved once the element has started
```

Asynchronous functions return a `Promise`.

## Languages

*Preview.*

```js
Ampify.i18n.define({ en: { hello: "Hello {name}" }, de: { hello: "Hallo {name}" } });
Ampify.i18n.t("hello", { name: "Lea" });  // this language, else English, else the key
Ampify.i18n.t("kit.tray.next");           // Ampify's own texts start with kit.
Ampify.i18n.language                      // two letters, such as "de"
Ampify.i18n.number(11974)                 // "11,974", "11 974", "11.974": as this language writes it (since 2.0)
Ampify.i18n.date(Date.now())              // "Dec 25, 2026", "25 déc. 2026" (since 2.0)
Ampify.i18n.time(Date.now())              // "2:05 PM", "14:05": as Windows' clock shows it (since 2.0)
```

The language follows Windows or the `language` setting: `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it`, `ko`, or
another code Ampify does not translate.

## Settings and storage

```js
Ampify.config.get(key, fallback)     // the element's own setting
Ampify.config.set(key, value)
Ampify.storage.get(key, fallback)    // a JSON value, permission storage
Ampify.storage.set(key, value)
Ampify.storage.remove(key)
Ampify.storage.clear()               // every value
Ampify.cache.get(key, fallback)      // permission storage
Ampify.cache.set(key, value)         // true once kept; over 1 MB it throws QuotaExceeded
Ampify.cache.remove(key)
```

| Store | Use it for | Limit |
|---|---|---|
| `config` | Settings, kept as `extensions.<id>.<key>` (`apps.`, `themes.`) | Own keys only |
| `storage` | Small state; loaded in full at start | 1 MB |
| `cache` | Data you can fetch again; the least used goes first | 32 MB, 1 MB per value |

`storage` follows the user in a backup (`ampify export`). Keep there what they would miss on a new PC, and give a sign-in
or a token a key that starts with `private.`: it stays on this one.

Without a fallback, `config.get` gives the default declared in the [manifest](manifest.md#settings), with its type. A
stored value the manifest does not take, such as a choice an update removed, reads as the default too (since 1.9.4).
When the user changes a setting in Ampify's settings page, the extension restarts.

## Errors and the log

Follow the log with `ampify logs --follow`. Each line names the element.

- An error in `main.js` or in a handler (timer, listener, click) is logged; the rest goes on.
- 5 errors in a minute, timeouts and memory included, stop the element ("stopped after 5 errors in a minute"). It
  starts again when switched off and on, or with Apple Music.

## Sandbox

Each element runs in its own [quickjs-ng](https://github.com/quickjs-ng/quickjs) engine. It has no file system, no
native calls, and no network beyond the hosts in its manifest. Interfaces are Apple Music's own controls, not a WebView.

## Versions and stability

`kitApi` is `MAJOR.MINOR`. A minor version only adds. A major version may remove or change stable functions; a removed
one stays for one more minor version, with a warning in the log.

**Stable** functions only change with a new major version. **Preview** functions work but may still change.

## Not in the API

- Native code (DLLs).
- Raw XAML in extensions: only themes and snippets ship XAML.
- Changes to the library other than an element's own playlists, and Apple's internal services.

## Themes, apps and snippets

| Element | What it is |
|---|---|
| Theme | `colors.ini`, `user.css`, `resources.xaml`, optional `main.js` ([format](../themes/format.md)) |
| App | A folder in `apps\<id>` that adds pages; `ampify app enable <id>` ([pages](api-interface.md#pages)) |
| Snippet | `user.css`, `resources.xaml` or both ([format](../themes/format.md#snippets)) |
