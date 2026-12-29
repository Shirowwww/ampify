---
title: Artwork, glass and effects
description: Use the song's cover, glass and acrylic, decorative images and bars that move with the music in an Apple Music theme.
---

# Artwork, glass and effects

The effects behind themes such as Glass and Artwork, each in a few lines.

## The cover as a background

```css
.window { background: artwork; }

.window::before {
    content: artwork cover;
    animation: drift 90s linear infinite;
}
```

| Write | You get |
|---|---|
| `background: artwork` | The song's cover, followed at each new song |
| `content: artwork cover` | The same as a layer that can move, with a cross-fade between songs |
| `content: immersion` | A moving wash of its colors, as behind Apple's full-screen player |
| `content: fluid` | Folds of its own colors, as light as the cover, that bend and curl with the bass and the mids ([its options](#the-fluid)). Text over it needs a shade |

`cover`, `contain` and `fill` set the fit.

## The fluid

`content: fluid(...)` takes a style, then any option followed by its value, in any order. What you leave out keeps its
usual value.

```css
.fullscreen-player > Grid::before {
    content: fluid(contour speed 60 turbulence 20 colors #0b1030 #5a2ee0 #ff5fa8);
}
```

| Option | From, to (usual) | What it changes |
|---|---|---|
| `silk`, `contour`, `bloom` | `silk` | The style: silk ribbons, glossy level lines, soft clouds |
| `speed` | 0, 300 (100) | How fast the folds travel |
| `turbulence` | 0, 100 (0) | Small eddies all over |
| `viscosity` | 0, 100 (50) | 0 runs like water, 100 like honey |
| `vortex` | 40, 200 (100) | The size of the whirls |
| `bass`, `mids` | 0, 200 (100) | How much each one pushes the folds. `bass 0` takes the surge of each hit away |
| `treble` | 0, 200 (0) | Eddies that follow the treble |
| `dynamics` | 0, 200 (100) | How much calmer the quiet parts of a song are. At 0 they flow like the loud ones |
| `scale` | 40, 250 (100) | The width of the folds |
| `relief` | 0, 200 (100) | Light and shade on the folds, 0 for flat colors |
| `saturation` | 0, 200 (100) | The strength of the colors |
| `light` | 10, 100 (100) | How light they are. Lower it behind white text |
| `blur` | 0, 100 (0) | A blur over the picture. `fluid(30)` is short for `fluid(blur 30)` |
| `glide` | 0, 10 (1.6) | Seconds from one song's colors to the next |
| `quality` | `low`, `medium`, `high` (`medium`) | About 20, 30 or 60 pictures a second, each one finer |
| `colors` | 2 to 8 colors | Yours instead of the cover's, as `#rrggbb` or `$name` |

It also works behind the whole window. A frosted pane blurs the folds away, so give the pages a clear tint:

```css
.window::before { content: fluid(silk speed 70 light 70); }

.navigation, .main-column, .page, .content-background { background: transparent; }
.content, .sidebar { backdrop: none; background: #59101014; }
```

Elements that ask for the same look share one picture. Each other look on screen is drawn on its own.

## Artwork that moves with the beat

```css
.lcd-artwork { animation: pulse on-beat; }

@keyframes pulse {
    from { transform: scale(.92); }
    to { transform: scale(1); }
}
```

It rests while the music is paused, and stays still with Windows' animation effects off. In the bar, grow up to
`scale(1)`: past it, the bar cuts the artwork's edges. In the full-screen player, use
`.fullscreen-artwork > AspectRatioGrid`, and in the Song panel `.panel-artwork`: both have room to grow.

A cover behind the window can do more: up to four animations add up on one element.

```css
.window::before {
    content: artwork cover;
    animation: drift 40s ease-in-out infinite alternate playing,
               pulse on-beat 700ms,
               sway on-beat 1200ms alternate;
}

@keyframes pulse { to { transform: scale(1.04); } }

@keyframes sway {
    from { transform: rotate(-1deg); }
    to { transform: rotate(1deg); }
}

@keyframes drift {
    from { transform: scale(1.12) translate(-20px, -10px); }
    to { transform: scale(1.12) translate(20px, 10px); }
}
```

- `pulse on-beat 700ms` grows on each beat, then falls back over 700 ms. Longer is softer.
- `sway on-beat 1200ms alternate` goes from one side to the other, 1200 ms each way. Faster beats do not hurry it: it
  turns on every second or fourth one. It stops halfway once the beats do.
- `on-song-beat` instead of `on-beat` counts the song's own beats, even where no bass plays (since 1.8.8).
- `drift` moves slowly on its own, and holds still in pause with `playing`.
- Keep one of the scales large enough to cover the window's corners while the artwork turns or moves.

## Moving the artwork from a script

A theme's `main.js` can lead the layer itself (since 1.8.8), with `"main": "main.js"` in the manifest, and `player.read` for the beat:

```css
.window::before { content: artwork cover; filter: blur(30px); transform: scale(1.1); }
```

```js
setInterval(() => {
  const poses = [];
  for (const { at, bar } of Ampify.music.beat().beats) {
    poses.push({ at: at - 60 }, { at, scale: bar ? 1.06 : 1.03, rotate: bar ? 0.6 : 0, easing: "ease-out" });
    poses.push({ at: at + 260, easing: "ease-in-out" });
  }
  if (poses.length) Ampify.artwork.play(poses);
}, 2000);
```

The script wakes up every two seconds and gives the next four; Windows does the rest. All the values are in
[the API](../extensions/api-interface.md#a-themes-artwork). While it moves, the window is drawn again at each frame of the
screen, so leave some rest between beats when you can.

## The cover's colors

```css
.playbar { backdrop: acrylic(var(--art-3, #0B0B10), 0.7); }
```

| Variable | Color |
|---|---|
| `--art-1` | The most common one |
| `--art-2` | The most vivid one |
| `--art-accent` | The same, made to read on your pages: for text, lines and bars. From 1.9.0 |
| `--art-3` | A dark, vivid one, for backgrounds |
| `--art-surface` | `--art-3` toned down, for a panel or a dialog people read on. From 2.0 |
| `--art-text` | Black or white, whichever reads best on `--art-1` |
| `--art-1-hex` and so on | Without `#`, to add an opacity: `#80var(--art-2-hex, FFFFFF)` |
| `--art-luma`, `--art-sat` | How light and how colored the cover is, from 0 to 1 |

Always give a fallback: they do not exist before the first song.

The album or playlist on screen gives the same with `--page-art-1` and the others, for `.list-page` and what it holds.
They come a moment after the page. Apple's own color for the page is there at once, on a panel behind the whole window
that stays from one page to the next:

```css
#SidebarTintPanel {
    opacity: 1;
    background: linear-gradient(to bottom, own(0.4, dark, #1E1E1E), #1E1E1E 45%);
    transition: background 250ms;
}
```

Apple writes that page for its own tint. If you hide the tint, set the page's mode too:

```css
.list-page > .page-background { opacity: 0; }
@media (prefers-color-scheme: dark) { .list-page { color-scheme: dark; } }
@media (prefers-color-scheme: light) { .list-page { color-scheme: light; } }
```

## Glass

```css
.sidebar { backdrop: acrylic($LayerFillColorDefaultBrush, 0.55); }
.playbar { backdrop: liquid-glass(#000000, 0.35, 20px, 1.8); }
```

| Value | What it does |
|---|---|
| `acrylic(tint, opacity)` | Windows' blur of what is behind, inside the window |
| `liquid-glass(tint, opacity[, blur[, saturation[, radius]]])` | A lighter glass: blur up to 40px (12 by default), more vivid colors (1.8 by default), a light along the top edge |

Give `liquid-glass` the element's corner radius, at most half its height, and it lights the whole outline, brighter where
the light falls: `liquid-glass(#000000, 0.35, 12px, 1.8, var(--panel-radius))`. Leave the border out then. Any other glass
is finished by a pale border: `border-color: rgba(255, 255, 255, 0.25)`. Avoid glass over Apple's full-screen
background, which is already blurred.

## The window's material

`--window-material` in `:root` gives the whole window one of Windows 11's materials: `mica`, `mica-alt`, `acrylic` or
`none`. It shows where the theme is see-through, so also set `--window-background: transparent` with
[`floating-panels`](layouts.md). Give the window's solid color as `--window-base` too: the Artwork colours snippet puts it
under its moving background, whose glass needs something solid behind it. Example: [`fluent`](../../themes/fluent/).

## Decorative images

```css
.lcd::before {
    content: url("images/dance.gif");
    width: 36px;
    height: 36px;
    horizontal-alignment: right;
    margin: 0 44 0 0;
}
```

`::before` goes behind the children, `::after` in front. GIFs play.

- They work on panels: `.lcd`, `.sidebar`, `.content` and `.lyrics-panel` are good places.
- Files of the theme's folder only: png, jpg, gif, bmp, webp or ico.
- Give a size, or the image takes the panel's.
- No state on them: `:hover::after` is refused. They never take a click.

## Bars that follow the music

```css
.lcd::after {
    content: bars(16, line, 60%);
    color: var(--art-accent, #FA2D48);
    width: 44px;
    height: 26px;
}
```

`bars(count, shape, height, width)`: only the count, from 2 to 32, is needed.

| Shape | What it draws |
|---|---|
| `bars` | Bars rising from the bottom (default) |
| `line` | One smooth line |
| `circle` | A ring; give it a square size |
| `mirror` | Bars growing up and down from the middle |

`thin` (default) or `thick` sets the width of the bars. They rest while the song is paused, and the sound is only read
while they are on screen. Example: [`display-equalizer`](../../themes/snippets/display-equalizer/).

## An image that rides the progress line

Put it in column 1 of the line's track. Side margins of half its width keep it centered on the song's position:

```css
.scrubber Grid#HorizontalTemplate::after {
    content: url("images/cat.gif") contain;
    grid-column: 1;
    width: 28px;
    height: 18px;
    margin: -15px -14px -3px;
}
```

Example: [`progress-line`](../../themes/snippets/progress-line/).

## The song playing in a list

```css
.list-item:playing > * > HoverGrid { background: #FF7A1F4A; }
.list-item:playing TextBlock { color: #FFFFD24A; }
```

## The line being sung

```css
.lyrics-line-content { border-radius: 8; }
.lyrics-line-content:current { background: #40FF5C8A; }
```

- A `margin` or `padding` on a line cuts the end of its words: leave them alone.
- Apple fades the lines itself, so an `opacity` on them does not hold.
- To blur the other lines, blur the column towards its edges: `blur(9px) edges(8% 50%)` in the side panel,
  `edges(28% 40%)` in full screen. Example: [`lyrics-style`](../../themes/snippets/lyrics-style/).

## Menus and tooltips

```css
.menu, .flyout, .tooltip { background: #282828; }
.menu-item:hover { background: #3E3E3E; }
```

They open outside the window's tree: a selector can reach inside a menu, not the button that opened it.
