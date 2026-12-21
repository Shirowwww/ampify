---
title: Spicetify themes
description: Use a Spicetify color.ini or import a whole Spicetify theme into Apple Music, and what carries over.
---

# Spicetify themes

A Spicetify `color.ini` works as it is. Its `user.css` does not: Apple Music has no HTML or Spotify classes.

## Import a theme

```bash
ampify theme import <folder | archive.zip | address> [id]
```

| Source | Example |
|---|---|
| A folder | `ampify theme import C:\Downloads\Sleek` |
| An archive | `ampify theme import Sleek.zip` |
| A GitHub repository | `ampify theme import https://github.com/catppuccin/spicetify` |
| A folder in a repository | `ampify theme import https://github.com/spicetify/spicetify-themes/tree/master/Sleek` |

You get the colors, an almost empty `user.css` for your rules, and a manifest. The original CSS and `theme.js` are kept
aside and never run. `--yes` replaces a theme with the same id.

## What each key becomes

| `color.ini` key | Apple Music elements | Fluent resource replaced |
|---|---|---|
| `main` | The page area | `SolidBackgroundFillColorBaseBrush`, `ApplicationPageBackgroundThemeBrush` |
| `sidebar` | `.sidebar`, `.lyrics-panel` | |
| `player` (or `sidebar`) | Behind the playback bar | |
| `card` (or `main-elevated`) | The song's display | `CardBackgroundFillColorDefaultBrush` |
| `text` | Sidebar text, song title | `TextFillColorPrimaryBrush` |
| `subtext` | Artist, times | `TextFillColorSecondaryBrush` |
| `playback-bar` (or `button`) | The progress bar | |
| `button`, `button-active`, `button-disabled` | | `AccentFillColorDefaultBrush`, `...SecondaryBrush`, `...DisabledBrush` |
| `main-elevated` | | `ControlFillColorDefaultBrush` |
| `highlight` | | `SubtleFillColorSecondaryBrush` |
| `selected-row` | Selected rows and cards | `SubtleFillColorTertiaryBrush` |
| `notification`, `notification-error` | | `SystemFillColorAttentionBrush`, `SystemFillColorCriticalBrush` |

- Spicetify 1 keys (`main_fg`, `main_bg`...) are read too.
- Every key works in `user.css` as `$key` or `var(--spice-key)`.
- The color of `main` decides light or dark mode, whatever the scheme's name.
- Your `user.css` wins over this translation.
- PascalCase keys replace the Windows resource of that name.

Colors alone change little: change shapes too.

## Rewrite the CSS

Replace Spotify's selectors with [Ampify's names](names.md). Most rules then work
([all properties](properties.md)).

| Spicetify CSS | In Ampify |
|---|---|
| `display: none`, `flex` | Hides, shows |
| Box, text, `opacity`, `transform`, `transition` | Work |
| `@keyframes` | On `opacity` and `transform` |
| Combinators, `:nth-child`, `:not`, `:hover`, `:focus`, `:active` | Work |
| `backdrop-filter` | `backdrop: acrylic(tint, opacity)` |
| `justify-content`, `align-items`, `gap` | Alignment or margins on the children |
| `overflow: hidden`, `clip-path: inset(...)` | Rectangles only |
| `filter` | `blur()` only |
| `pointer-events`, `cursor`, `mix-blend-mode`, `text-transform` | No equivalent |
| `${xrdb:...}` colors (pywal) | Refused |
| `theme.js` | Does not run: write a `main.js` with the `Ampify` API |
