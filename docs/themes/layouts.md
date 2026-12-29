---
title: Layouts
description: Floating panels, a playback bar at the bottom, a column for side panels and window sizes in an Apple Music theme.
---

# Layouts

Move Apple Music's zones with a ready-made layout, then add your own rules after it.

```css
:root { --gap: 10; --panel-background: #121212; }

@import "ampify:floating-panels";
@import "ampify:bottom-bar";
```

| Layout | What it does |
|---|---|
| `ampify:floating-panels` | The sidebar and the pages become two rounded panels |
| `ampify:bottom-bar` | The playback bar goes to the bottom, across the window |
| `ampify:centre-bar` | After `bottom-bar`: the buttons in the middle, the progress line under them |
| `ampify:scrollbars` | Thin scroll bars inside their panel. Part of `floating-panels` |

Import them in that order. They also handle small windows, the folded sidebar and Ampify's own buttons.

## Variables of the layouts

The ones most themes set:

| Variable | Default | What it sets |
|---|---|---|
| `--window-background` | `#0B0B0D` | The window around the panels |
| `--panel-background` | `#17171A` | The panels |
| `--panel-radius` | `10px` | Their corners |
| `--band-background` | `#1E1E22` | The band under an album's songs |
| `--gap` | `8` | The space around and between them |
| `--bar-height` | `72` | The bottom bar's height |
| `--song-width` | `560` | The song's width on it |
| `--artwork-veil` | Apple's | 0 to 1: the veil on the bar's artwork under the pointer |
| `--artist-foot` | `--panel-background` | The color an artist's page fades to under its picture, on a dark scheme. Give a solid one when your panels are glass. From 1.9.0 |

For finer work:

| Variable | Default | What it sets |
|---|---|---|
| `--content-top` | `64` and two gaps | Where the pages start, with the bar at the top |
| `--page-top` | `8`; `40` with `bottom-bar` | The space above a page's first line |
| `--bar-top-end` | `150` | The room for the window's buttons, with the bar at the top |
| `--caption-room` | `40` | The same strip with the bar at the bottom |
| `--sidebar-top` | `--caption-room` | Where the sidebar starts |
| `--compact-pane` | `48` | The folded sidebar's width |
| `--bar-room` | The bar and two gaps | The room the panels leave for the bar |
| `--bar-inset`, `--bar-inset-end` | `--gap` | The bar's distance from the window's sides |
| `--bar-reach`, `-folded`, `-end`, `-end-folded` | From `--gap` | How far the bar goes past the page's column before the first layout |
| `--bar-band-reach` | `--compact-pane` | How far a band at the top goes back under the sidebar |
| `--song-width-medium`, `-folded`, `-narrow`, `-small` | `520`, `460`, `400`, `340` | The song's width in windows of 1600, 1323, 1100 and 960 pixels or less |
| `--song-width-centred`, `--song-width-centred-medium` | `400`, `340` | The same with `centre-bar`, over 1600 pixels and under. Narrower, it reads `-folded`, `-narrow` and `-small` too, with `350` (`330` at 1200), `315` and `250` of its own |
| `--song-over-line` | `0` | `centre-bar`: how far a song without the display's box may run on over the line. Ampify always ends it short of the buttons. Add `--line-scale: 1`, so the line keeps its length when the user gives the song more room |
| `--line-inset`, `--time-room`, `--transport-lift` | The song's width; `40`; `12` | `centre-bar`: the line's sides, room for the times, space above the line |
| `--times-room` | `84` | `bottom-bar`: what the artist's line leaves to the times under the pointer. `0` if your theme hides them |

The user can replace `--panel-radius` and `--gap` in Ampify's settings, so use the variables rather than numbers.

Ampify sets two of them for you to read: `--song-scale` (1.25 or 1.5 when the user gives the song more room) and
`--topbar-room` (`40` while the search field is at the top of the window).

## The playback bar's place

The user picks it for every theme: as the theme plans, top, bottom or centered. Your manifest gives your own choice,
`"playbar": "bottom"`, and your rules follow the place in use:

```css
@import "ampify:floating-panels";

@setting bar-position = Bottom {
    @import "ampify:bottom-bar";
}

@setting bar-position = Centred {
    @import "ampify:bottom-bar";
    @import "ampify:centre-bar";
}
```

`bar-position` is `Top`, `Bottom` or `Centred`. Do not declare it: Ampify does. If your theme
never mentions it, or says nothing about the place the user picked, Ampify adds its own layout for that place.

One of your settings can move the bar for some of its options:

```json
{"key": "surface", "label": "Pages", "type": "choice", "options": ["Cards", "Apple layout"], "default": "Cards",
 "playbar": {"Apple layout": "top"}}
```

## A column for side panels

Panels such as the Song panel float over the page. Leave room on the right of `.content`, a panel's width (380) and
two gaps, and they dock there:

```css
.content { margin: var(--caption-room, 40) calc(380 + var(--gap) * 2) var(--bar-room, 80) calc(var(--gap) * 2); }
```

## Window sizes

```css
@media (max-width: 1324px) { .lcd { visibility: collapsed; } }
@media (prefers-color-scheme: light) and (max-width: 1324px) { .sidebar { opacity: 0.9; } }
```

`min-width`, `max-width`, `min-height` and `max-height`, joined by `and`, without variables. Apple Music folds its
sidebar at 1324 pixels; when the user keeps it folded, the `1324` rules hold at every width.

`prefers-color-scheme` follows the theme's scheme in use, whatever Windows says.

## What snippets and extensions read

Set these and the other elements follow your theme.

| Set | Who follows |
|---|---|
| `--panel-radius` | The panels of extensions: their corners |
| `--popup-background` | The same panels when they float over the pages: a color, or `light-dark(<light>, <dark>)` with `none` for a mode you leave. Without it, the one of your menus. From 2.0 |
| `--card-background` | The cards of every page, Apple's settings and Ampify's included, over a theme that colors them. For a snippet, which has no `colors.ini`. Same values. From 2.0 |
| `--bar-radius`, `--lcd-radius` | Snippets that draw over the bar or the song's display |
| `--artwork-size` | Spinning artwork. Only if you resize the bar's artwork |
| `--mini-window: compact` | Apple's mini player shrinks to the song's row |
| Your accent | Apple's controls, the progress line, extensions' marks |

## Change a layout further

The layouts are plain CSS, in
[`src/core/theme/layouts/`](https://github.com/Shirowwww/ampify/tree/main/src/core/theme/layouts). Copy one into your
`user.css` instead of importing it. Keep these rules, which Ampify's code relies on:

- `.now-playing { grid-column-span: 2; }`: Ampify ends the song before the first button;
- the `1324px` and `1325px` bounds: they follow the folded sidebar;
- `--caption-room: 40`: the search field is drawn in that strip;
- `Grid#ShadowCaster { visibility: collapsed; }`: Ampify then outlines the sidebar opened over the pages.
- Hide `.apple-logo` with `opacity: 0`, never `visibility`, or it can come back over the song's title.
