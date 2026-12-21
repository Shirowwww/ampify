---
title: Your first theme
description: Make an Apple Music theme on Windows in a few minutes, with live reload, color schemes and CSS, then publish it.
---

# Your first theme

A theme is colors plus CSS, and Apple Music updates as you save. You need Ampify, Apple Music open and a terminal.

## 1. Create it

```bash
ampify new theme my-theme
ampify dev my-theme
```

| File | What it holds |
|---|---|
| `manifest.json` | Name, author, version, default scheme |
| `colors.ini` | The colors, one section per scheme (`[Night]` and `[Day]`) |
| `user.css` | Shapes and effects |

Leave the terminal open: each save shows within a second. To see the other scheme:
`ampify theme set my-theme --scheme Day`.

## 2. Change the colors

`colors.ini` uses Spicetify's names:

| Key | What it colors |
|---|---|
| `main` | The page background. Also decides light or dark mode |
| `sidebar` | The sidebar |
| `player` | The playback bar |
| `card` | The song's display in the bar |
| `text`, `subtext` | Text and secondary text |
| `button` | The accent |
| `main-elevated`, `highlight` | Buttons and hover |

Values are hexadecimal: `FF7A85`, `#FF7A85`, or `#80FF7A85` with the transparency first.

With many schemes, name them in pairs, `Blue Dark` and `Blue Light`, give each the same keys, and put your best pair
first ([how `auto` picks](format.md#the-users-choices)). Keep text at 4.5:1 on `main` and `main-elevated`;
[`ampify theme replay`](../development/offline-bench.md) checks it.

## 3. Change the shapes

`user.css` names Apple Music's zones with CSS classes, and reads colors as `$main` or `var(--spice-main)`.

```css
.sidebar { backdrop: acrylic($sidebar, 0.6); }

.page { background: linear-gradient(135deg, $main 0%, #2A1F45 100%); }

.transport AppBarButton:hover { transform: scale(1.15); }
```

| Name | Zone |
|---|---|
| `.sidebar` | The sidebar |
| `.playbar` | The playback bar |
| `.lcd`, `.lcd-artwork-image` | The song's display, and its artwork |
| `.transport AppBarButton`, `.play-button` | The playback buttons; play or pause |
| `.content`, `.page` | The page area, a page |
| `.card`, `.card-title` | A card and its title |
| `.track-row` | A song in an album or playlist |

All names are in [names.md](names.md), all properties in [properties.md](properties.md). For anything else,
`ampify devtools` writes the page's tree to `logs\inspector.txt`.

- A `z-index` below 10 on `.playbar` slides it under the pages.
- A size on every `TextBlock` also changes page titles: write `.track-row TextBlock`.
- To plan the bar at the bottom, see [the playback bar's place](layouts.md#the-playback-bars-place).

## 4. Check and publish

```bash
ampify theme check my-theme
ampify publish my-theme
```

`check` reports each refused rule with its line. Before [publishing](../extensions/catalog.md), replace
`your-github-username` in `manifest.json`.

## A snippet

A snippet is one small change, switched on by itself on top of any theme. Its rules win over the theme's.

```bash
ampify new snippet my-snippet
ampify dev my-snippet
```

Users turn it on in the Marketplace or with `ampify snippet enable my-snippet`.

## From Spicetify

```bash
ampify theme import https://github.com/catppuccin/spicetify
ampify theme set catppuccin --scheme mocha
```

The colors carry over ([details](spicetify.md)). For finished examples, read [themes/](../../themes).
