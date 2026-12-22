---
title: Theme files and selectors
description: The files of an Ampify theme, how user.css picks the parts of Apple Music, variables, theme settings and snippets.
---

# Theme files and selectors

What goes in a theme's folder, and how `user.css` points at a part of Apple Music. New to themes? Start with
[Your first theme](guide.md).

```
my-theme/
  manifest.json     id, name, version, settings
  colors.ini        the color schemes
  user.css          the rules
  preview.png       the Marketplace picture
  resources.xaml    a XAML resource dictionary (optional)
  main.js           a script that runs with the theme (optional)
  images/  fonts/  templates/
```

The folder's name is the theme's id. The [manifest](../extensions/manifest.md) has its own page.

## colors.ini

One section per color scheme. The first is the default, unless the manifest's `defaultScheme` names another.

```ini
[Dark]
main = 1C1C1E
button = FA2D48
AccentFillColorDefaultBrush = 0A84FF
```

| Key | What it is |
|---|---|
| Lowercase, such as `main` or `button` | A Spicetify color ([what each becomes](spicetify.md#what-each-key-becomes)) |
| PascalCase, such as `AccentFillColorDefaultBrush` | One of Windows' own colors, replaced everywhere it is used |

Colors are hexadecimal: `FA2D48`, `#FA2D48`, or `80FA2D48` with the opacity first. In `user.css`, `$button` reads one.
`$` also reads a Windows color the theme does not set, except inside a gradient or `acrylic()`.

From your accent, Ampify works out the rest: hover and pressed shades, switches, sliders, links, the progress line and
the text on top. A key you set yourself is never replaced.

## Selectors

`user.css` is a subset of CSS that points at Apple Music's elements.

```css
.playbar { background: #1C1C1E; }
.playbar > TextBlock { color: $TextFillColorPrimaryBrush; }
.card:hover { transform: scale(1.04); }
```

| Selector | What it reaches |
|---|---|
| `.sidebar`, `.card` | A zone, by its [stable name](names.md). Prefer these: they survive Apple's updates |
| `#Bar`, `Grid`, `*` | An element by its name, by its type, or all of them |
| `A B`, `A > B`, `A + B`, `A ~ B` | As in CSS |
| `:hover`, `:active`, `:focus`, `:focus-within` | Under the pointer, pressed, with the keyboard focus |
| `:playing` | The list row of the song playing |
| `:current` | The lyrics line being sung |
| `:checked`, `:selected`, `:disabled` | A switch that is on, a selected row, a greyed control |
| `:idle` | While no song is loaded |
| `:first-child`, `:last-child`, `:only-child`, `:nth-child(2)`, `:nth-last-child(2)` | A place among the children |
| `:not(B)`, `:has(B)`, `:has(> B)` | As in CSS, with a simple `B` |
| `::before`, `::after` | A [decorative image](effects.md#decorative-images) |

- One of `:hover`, `:active`, `:focus` or `:current` per selector. It can sit on an ancestor:
  `.track-row:hover .favorite-button { opacity: 1; }`.
- No `[attribute]` and no `odd` or `2n+1`. A rule that uses one is ignored, and the log says so.
- Template names such as `#RootGrid` come up many times: put them under a named parent.

## Which rule wins

`!important` first, then the source, then the specificity, then the last one written. The sources, from weakest to
strongest: the theme, each snippet in alphabetical order, then the user's sidebar and home choices.

`revert` gives a property back to Apple: `.now-playing { margin: revert; }`.

## Variables

```css
:root {
    --background: #1C1C1E;
    --gap: 12;
}

.content {
    background: var(--background);
    margin: var(--gap) calc(var(--gap) * 2);
}
```

- They go in `:root`, and are worked out once, when the theme loads. A `:root` inside `@media` is ignored.
- `var(--name, fallback)` covers a missing one. `calc()` takes `+ - * /`, `min()` and `max()`.
- Snippets see the theme's variables.

## Theme settings

Declare them in the [manifest](../extensions/manifest.md#settings). They show in **Settings > Ampify > Look**, and a
change applies at once.

```json
"settings": [
  {"key": "title-size", "label": "Page titles", "type": "number", "min": 20, "max": 60, "default": 34},
  {"key": "hide-app-name", "label": "Hide the Music title", "type": "toggle", "default": false},
  {"key": "play-button", "label": "Play button", "type": "choice", "options": ["White", "Green"], "default": "White"}
]
```

```css
.page-title { font-size: var(--setting-title-size)px; }

@setting hide-app-name { .app-name { visibility: collapsed; } }
@setting play-button = Green { .play-button > Grid#Root { background: $AccentFillColorDefaultBrush; } }
```

`@setting key`, `@setting key = value` and `@setting key != value` hold rules, `:root`, `@media`, `@import` or another
`@setting`. A setting that changes nothing with the others as they are is greyed out by itself.

## Snippets

A snippet is a small `user.css` that works on top of any theme, and with none. Its manifest says `"kind": "snippet"`.

- Its rules win over the theme's.
- It sees the theme's colors, variables and fonts, and can have settings of its own.
- It never replaces the theme's `::before` or `::after` image in the same place.
- It has no `colors.ini`.

Example: [`round-corners`](../../themes/snippets/round-corners/).

## The user's choices

These settings change every theme, yours included. You have nothing to do for them.

| Setting | Effect on a theme |
|---|---|
| Accent (`theme.accent`) | Replaces the theme's accent and what comes from it. A color written in hexadecimal stays: write `$AccentFillColorDefaultBrush` where yours should follow |
| Scheme (`theme.scheme`, `theme.schedule`) | Picks a scheme, follows Windows, or follows the clock. With `auto`, a scheme named `Dark` or `Night` is the dark one, `Light` or `Day` the light one |
| Glass effects (`theme.glass`) | `balanced` stops shadows and endless animations, except `on-beat`. `eco` also paints glass as plain colors, without blur |
| Playback bar (`apple.playbar`) | Moves the bar ([layouts](layouts.md#the-playback-bars-place)) |
| Space around panels (`apple.panelGap`) | Replaces `--gap`. Write your own margins with `var(--gap)` and they follow |
| Panel corners (`apple.panelCorners`) | Replaces `--panel-radius`. No need for a setting of your own |

`"accent": "artwork"` in the manifest makes a theme start on the color of the song's cover.

## resources.xaml

A XAML resource dictionary, for what CSS cannot say. Each `x:Key` must be a color key of Apple Music or Windows. One
unknown key refuses the whole theme, and the log names it.

## Check a theme

```
ampify theme check my-theme
```

It lists each rule kept and each problem, without Apple Music. In Apple Music, `ampify logs --follow` shows what was
applied or refused, and `ampify devtools` writes the elements on screen to `logs\inspector.txt`.

## What Ampify adds

Some of Apple's defaults clash with a theme, so Ampify adds a rule under yours. Write the same property on the same
name to keep your own.

| When the theme has | Ampify gives it to |
|---|---|
| An accent | The progress line, the bars of the row playing, Up Next's buttons |
| A link color or an accent | The artist of an album |
| Text colors | The song's title and artist, card subtitles, shelf headers |
| Selected-row or card colors | Apple's lists, the top results of a search |
| Rounded corners on `.lcd` | The progress line, which stops before the corner |
| A `:hover` on `.track-row` or `.card` | Apple's own highlight goes; a card keeps room to grow |

## Limits

- Images and fonts must be in the theme's folder.
- Apple can rename an element in an update. The stable names follow; `#names` may not.
- A new page takes the theme within a fraction of a second.
