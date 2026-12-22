---
title: CSS properties
description: Every property user.css can write in Apple Music, with its values, plus transitions, animations, filters and fonts.
---

# CSS properties

What `user.css` can write. An unknown property is ignored, and the log suggests the right one. When the theme goes,
every value comes back as it was.

## Colors and backgrounds

| Property | Values |
|---|---|
| `background` | A color, `$name`, `transparent`, `linear-gradient(...)`, `url(images/x.png) cover`, `artwork`, `own(0.4)` |
| `backdrop` | `acrylic(tint, opacity)` or `liquid-glass(tint, opacity[, blur[, saturation[, radius]]])` ([glass](effects.md#glass)) |
| `color` | Text and icons. Same values as `background`, except `own()` |
| `border-color`, `border-width` | A color; 1 to 4 lengths |
| `border-radius` | 1 to 4 lengths. Past half the height, a button becomes a pill |
| `opacity` | 0 to 1 |
| `color-scheme` | `light`, `dark` or `normal`: the mode this element and its children draw in |

`background: own(0.4)` is the color Apple Music gives the element, at that opacity, and follows it from page to page.
`own(0.4, dark)` darkens it until white text reads on it, and `own(0.4, #1E1E1E)` lays it over a color. It works on grids and borders, without `:hover`, and is
transparent where Apple paints an image, a gradient or nothing.

`light-dark(#000000, #FFFFFF)` is the first color where the element draws in light mode, the second in dark. The element's
own mode counts, not the theme's scheme: Apple Music draws an album's page light or dark to suit its cover.

`linear-gradient` takes an angle or `to right`, then two colors or more. A background from one opaque color to another
has no visible steps, and may start from Apple's: `linear-gradient(own(0.4, #1E1E1E), #1E1E1E 45%)`. Image fits are `cover`, `contain` and `fill`.

## Rows, switches and sliders

Apple's lists and toggles paint their states with properties of their own.

| Property | On | Paints |
|---|---|---|
| `hover-background`, `active-background` | `.list-item` | The row under the pointer, pressed |
| `selected-background`, `selected-hover-background`, `selected-active-background` | `.list-item` | The selected row |
| `checked-color` | A toggle such as `.shuffle-button` | Its icon while on |
| `track-height`, `track-radius` | `.scrubber` | The progress line's thickness and corners |
| `thumb-visibility` | `.scrubber` | The line's thumb |

On a slider, `color` fills the part before the thumb and `background` the rest.

## Text

| Property | Values |
|---|---|
| `font-family` | A font's name, or `url(fonts/Inter.ttf#Inter)` |
| `font-size` | Pixels, or `120%` and `1.2em` of the element's own size |
| `font-weight` | `normal`, `bold`, or 1 to 1000 |
| `font-style` | `normal`, `italic`, `oblique` |
| `letter-spacing` | `0.05em` or pixels |
| `line-height` | Pixels or a factor, such as `1.5` |
| `text-align` | `left`, `center`, `right`, `justify` |
| `text-overflow` | `ellipsis`, `clip` |
| `white-space` | `nowrap`, `normal` |
| `font-role` | A [font role](#fonts) |

Set on a panel, these go to the texts inside it, as CSS inherits them.

## Size and place

| Property | Values |
|---|---|
| `width`, `height` | A length or `auto`. On `.artwork`, a larger size lifts Apple's own limit |
| `min-width`, `max-width`, `min-height`, `max-height` | A length |
| `margin` | 1 to 4 lengths, negative allowed |
| `padding` | 1 to 4 lengths, not negative |
| `horizontal-alignment` | `left`, `center`, `right`, `stretch` |
| `vertical-alignment` | `top`, `center`, `bottom`, `stretch` |
| `grid-row`, `grid-column` | From 0, for the children of a `Grid` |
| `grid-row-span`, `grid-column-span` | From 1 |
| `order` | The place among the parent's children, from 0 |
| `move-to` | A selector: the element moves into the one it names |
| `z-index` | The highest is in front |
| `direction` | `ltr`, `rtl` |
| `compact-pane-length` | On `.navigation`: the folded sidebar's width |
| `window-inset-left`, `window-inset-right` | A side measured from the window's edge, for a bar that runs under the sidebar |

## Show, hide and cut

| Property | Values |
|---|---|
| `visibility` | `visible`, `collapsed` |
| `display` | `none` hides, anything else shows |
| `overflow` | `hidden` cuts what spills out |
| `clip-path` | `inset(top right bottom left)`; rectangles only |
| `template` | `url(templates/x.xaml)`: a whole control template |

## Effects

| Property | Values |
|---|---|
| `transform` | `scale()`, `rotate()`, `translate()` and their X and Y forms |
| `transform-origin` | Percentages, or `center`, `top`... |
| `box-shadow` | One depth from 0 to 100px. Windows picks the color and the blur |
| `filter` | [Blur and color filters](#filters) |
| `transition`, `animation` | [Below](#transitions) |
| `content` | On `::before` and `::after`: [an image, the cover or music bars](effects.md) |

## Not there, and what to use

| CSS | Use |
|---|---|
| `background-color`, `backdrop-filter` | `background`, `backdrop` |
| `border` | `border-width` and `border-color` |
| `gap` | `margin` on the children |
| `justify-content`, `align-items` | The two alignments, on the children |
| `overflow-x`, `overflow-y` | `overflow` or `clip-path` |
| `pointer-events`, `cursor`, `text-transform`, `mix-blend-mode` | Nothing |

## Transitions

```css
.card { transition: transform 180ms, opacity 150ms; }
.card:hover { transform: scale(1.04); }
```

`transform`, `opacity`, plain `background` colors and `filter` can move, for up to 5 seconds; `all` means the four.
The easing is always Windows' own.

`width` moves too, when named: use it on small elements only, since it lays the interface out at each frame.

Three things to know:

- Scale a button, not the icon inside it, which would drift.
- To zoom the bar's artwork, scale `.lcd-artwork:hover .lcd-artwork-picture`.
- The play button and the sidebar's entries take a transition of `transform` only.

## Animations

```css
.play-button:hover { animation: breathe 1.2s ease-in-out infinite alternate; }

@keyframes breathe { to { transform: scale(1.08); opacity: .8; } }
```

- Stops move `opacity`, `transform` and a plain `background` color.
- The usual words work: duration, easing, delay, count or `infinite`, direction, fill mode. No `steps()`, no negative
  delay.
- `playing`, with `infinite`, runs only while a song plays, like a turntable: `spin 20s linear infinite playing`.
- `on-beat` follows the bass instead of a clock: the element moves to the last stop on each kick or bass note, then falls
  back to the first. A duration says how long it takes to fall back (`500ms` without one), and `alternate` makes it swing
  from one stop to the other instead. Nothing else but an easing. See
  [examples](effects.md#artwork-that-moves-with-the-beat).
- `on-song-beat` (since 1.8.8) is `on-beat` on the beats Apple's analysis gives the song: one move on every beat, a
  stronger one on the first of each bar, right again at once after a seek. It follows the bass in a song without
  analysis. Take `on-beat` for the kick itself, whose force it follows.
- An endless animation runs at 30 frames a second (`on-beat` and `on-song-beat` at 60 or more), and stops while Apple Music is hidden.
- Apple moves some elements itself, such as `.lcd-artwork-image`: animate their parent.
- With Windows' animation effects off, nothing moves.

## Filters

```css
.artwork { filter: duotone(#1B1035, var(--accent, #FA2D48)); transition: filter 400ms; }
.lyrics-panel .lyrics-lines { filter: blur(9px) edges(8% 50%); }
```

| Filter | What it does |
|---|---|
| `blur(3px)` | Up to 20px, or 35px on `::before` and `::after` (since 1.8.8) |
| `blur(9px) edges(10% 50%)` | Blurs only towards the top and the bottom |
| `saturate()`, `grayscale()`, `sepia()`, `brightness()`, `contrast()`, `invert()`, `hue-rotate(90deg)` | As in CSS |
| `tint(color[, amount])` | Multiplies the colors by one |
| `duotone(dark, light)` | Prints the image in two inks |

On `::before` and `::after` (since 1.8.8), the filter takes the layer's own picture and nothing around it, before its
`opacity`: `blur(0)` is the untouched picture.

```css
.window::before { content: artwork cover; opacity: 0.6; filter: blur(30px); }
```

Filter a column or one artwork, not each row of a long list: it is drawn again at every change. What Apple paints
outside XAML, such as the picture behind an artist's page, cannot be filtered: put a `backdrop` on the layer above, as
[`artist-backdrop`](../../themes/snippets/artist-backdrop/) does.

## Fonts

Put the file in the theme's folder: `font-family: url(fonts/Inter-Regular.ttf#Inter)`, with the family's name after
`#`. Icons keep their font.

A font role names the font of a kind of text, so that extensions can follow it:

```css
:root {
    --font-title: "Segoe UI Variable Display";
    --font-title-weight: bold;
    --font-title-size: 30px;
}

.page-title { font-role: title; }
```

`caption`, `body`, `body-strong`, `subtitle`, `title`, `title-large` and `display` exist by default. Add your own the
same way.
