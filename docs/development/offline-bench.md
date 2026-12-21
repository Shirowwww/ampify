---
title: Offline bench
description: Check an Apple Music theme without Apple Music on screen, by running the real theme engine on a saved interface tree.
---

# Offline bench

Check a theme without Apple Music on screen: `ampify theme replay` runs the real theme engine on a saved interface tree.
A screenshot is still the proof that a change works.

## Use it

1. Open the page to check in Apple Music.
2. Run `ampify devtools`, then copy `logs\inspector.json` under a name of your own.
3. Replay a theme on it:

```
ampify theme replay themes\glass --tree home.json --out out\glass
```

Open `out\glass\wireframe.svg` and `report.json`.

## What it checks

| Checked | Not checked |
|---|---|
| Elements each rule reaches, selectors that reach nothing | Real rendering: images, acrylic, shadows |
| Values written, including `:hover`, `:focus`, `:active` | Animations, transitions, visual states |
| What Apple Music would refuse or crash on, with the reason | Apple's code writing values back, rebuilding pages |
| That the theme settles: after the first pass, nothing is written | Resource keys outside the inspector's list; `resources.xaml` content |
| `@media` rules, loader problems | The mini player window |
| Text contrast | Apple's colours in the other light or dark mode |

## Options

```
ampify theme replay themes\greenroom --tree home.json --out out\greenroom --window 1280x800 --scheme Dark
ampify theme replay none --tree home.json --out out\snippet --snippet themes\snippets\square-corners
ampify theme replay none --tree home.json --out out\bottom --set apple.playbar=bottom
ampify theme replay themes\artwork --tree home.json --out out\artwork --artwork #204080,#40C0FF,#102030
```

| Option | What it does |
|---|---|
| `<folder>` or `none` | The theme. `none` replays snippets alone, or Apple's look |
| `--tree <inspector.json>` | The saved tree |
| `--out <folder>` | Where the results go |
| `--settings <settings.txt>` | Settings to start from; `theme.active` is replaced |
| `--set key=value` | One setting, applied after the file |
| `--snippet <folder>` | A snippet to enable. Repeatable |
| `--scheme <name>` | The colour scheme |
| `--window <W>x<H>` | The window size for `@media` |
| `--passes <n>` | Most passes before giving up (8) |
| `--minute <n>` | Time for `theme.schedule`, in minutes from midnight (720) |
| `--as-recorded` | Keep the values as recorded under the dump's theme |
| `--artwork <colours>` | One to three `#RRGGBB`, or a palette file. Feeds `art-*` variables |
| `--compare <folder>` | Replay a second theme and write `diff.json` |
| `--then <folder>` or `none` | Removal check: switch to a second state and list what the first left behind. Not with `--compare` |
| `--then-snippet <folder>` | A snippet on in the `--then` state. Repeatable |

| Exit code | Meaning |
|---|---|
| 0 | The theme settled |
| 1 | It did not, failed, or `--then` found leftovers |
| 2 | Wrong use: bad `--set`, bad folder or window size |

To compare two builds or two edits, replay into two folders, then run `ampify theme diff out\before out\after --out
diff.json`. It exits with 1 when something changed.

## Read the results

| `report.json` member | Content |
|---|---|
| `theme`, `scheme`, `dump` | What was replayed |
| `settled`, `passes` | Whether it settled; changes and refusals per pass |
| `warnings` | What the dump lacks, loader problems, what kept being written |
| `rules`, `unmatched` | Each declaration with its matches; selectors matching nothing |
| `refused` | What could not be applied, and why |
| `contrast`, `texts` | Legibility, and each text that is not fine |
| `final`, `hover` | Values before and after; values under pointer, focus or press |
| `artwork`, `decors`, `resources`, `dictionary` | Artwork colours, `::before` and `::after` images, resources written |
| `then`, `leftovers` | With `--then` |
| `journal` | The engine's log |

`wireframe.svg` draws each visible element with its final colours; hover one to see its label. Reports replace your
profile folder with `%USERPROFILE%`, so they can go into a ticket.

### Contrast

Only texts whose colour or background the theme changed are judged: 4.5:1, or 3:1 for large text (24 px, or 18.66 px
bold) and icons. Images, gradients and acrylic are passed over and counted. A text on an Apple colour of the other
mode is `not judged`.

## Scrub a dump

Do this before a dump leaves your PC. Raw dumps never go into the repository.

```
ampify theme scrub inspector.json inspector-scrubbed.json
```

It replaces texts, names, addresses, paths and ids, and keeps types, sizes, colours and states. `ampify theme replay
--tree inspector.json --scrub out.json` does the same.

Version 1 dumps still replay, without window size: `@media` rules then need `--window`.

## Record a corpus

On a PC where Apple Music runs with Ampify, record every page in one go. Dumps are scrubbed.

```
pwsh -File scripts\record-corpus.ps1 -Corpus D:\corpus\2026-11-06
pwsh -File scripts\record-corpus.ps1 -Pages home,album,lyrics -States idle
```

| Option | What it does |
|---|---|
| `-Corpus <folder>` | Output (`.\corpus`) |
| `-Pages a,b` | home, new, radio, albums, album, artist, playlists, songs, search, settings, lyrics, queue, marketplace, dialog. All by default |
| `-States idle,playing` | Nothing playing, then a song (skipped if none is loaded) |
| `-Theme <id>` | Theme while recording. Empty: Apple's look, on which any theme replays |
| `-Search <words>` | What to search for (`piano`) |
| `-Ampify <ampify.exe>`, `-Kit <folder>` | The CLI and the Ampify folder to use |
| `-TimeoutSeconds <n>` | Wait per page (30) |
| `-ListPages`, `-ScrubOnly <file>` | Only print the plan; only scrub an existing dump |

It drives Apple Music in the background and never buys, signs in or changes the library. `index.json` lists each page
and why one was skipped.

The code is in `src/core/theme/replay*.cpp`, `inspector.cpp` and `src/cli/theme_replay.cpp`.
