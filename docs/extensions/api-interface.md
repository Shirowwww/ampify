---
title: "API: interface"
description: Add buttons, menus, popups, panels, pages and full-screen views to Apple Music, with plain nodes or React.
---

# API: interface

Ampify draws your interface with Apple Music's own controls. It runs in the interface process.

```js
const { h } = Ampify.React;
Ampify.ui.playbar.addButton({
  label: "Hello",
  onClick: () => Ampify.ui.popup.open(h("text", null, "Hi!")),
});
```

This needs `ui.playbar` and `ui.popup`.

## Buttons and menus

```js
Ampify.ui.topbar.addButton({ label, icon, onClick, active })   // returns an id
Ampify.ui.playbar.addButton({ label, icon, onClick, active, beside, player })
Ampify.ui.sidebar.addItem({ label, icon, onClick, active })    // icon: a Segoe Fluent Icons glyph
Ampify.ui.menu.addItem("context" | "app", { label, icon, onClick, disabled, kinds })
Ampify.ui.menu.addItem("context" | "app", { label, icon, items: [{ label, icon, onClick }] })  // submenu
Ampify.ui.topbar.remove(id)         // also playbar, sidebar and menu; false if not yours
Ampify.ui.setLabel(id, label)       // top bar and play bar buttons
Ampify.ui.setActive(id, on)         // accent color while on
Ampify.ui.setDisabled(id, disabled) // greyed: buttons and menu entries
```

Without `onClick`, a top bar or play bar entry is only text. Top bar buttons sit next to the lyrics and queue buttons.

| Option | Effect |
|---|---|
| `beside: "volume"` | Right after the volume button (since 1.3.2); other names throw |
| `player: true` | Also in the full-screen player (since 1.5.6) and mini player (since 1.6, two buttons) |
| `kinds: ["song", "album"]` | Context entry only for those kinds of item |

- `"app"` is the main menu; its `onClick` gets `{}`.
- `"context"` is the menu of a song, album or playlist; `onClick` gets `{ title, item }`.
- `item` is `{ kind, id, canonicalId }`, each id missing when Apple gives none. `item` itself can be missing.
- `kind` is `song`, `album`, `artist`, `composer`, `genre`, `playlist`, `station`, `video`, `concert` or `container`.
- A submenu holds up to 20 entries, one level, and has no `onClick`.
- A sidebar entry is on by itself while your page is open.

## The progress line and badge

All need `ui.playbar`. Check that each function exists on older releases.

```js
Ampify.ui.playbar.mark(id, from, to)      // ticks and shading for your button, 0 to 1 (since 1.3)
Ampify.ui.playbar.readout(totalMs)        // time under the pointer (since 1.3)
Ampify.ui.playbar.onHover(fn)             // fn(0 to 1, or null); returns the unsubscribe (since 1.3)
Ampify.ui.playbar.audioBadge({ label, icon })  // renames the Lossless badge (since 1.5.9)
```

- `mark`: without `to` only one tick shows; without `from` the line is cleared.
- `readout`: pass the song's length, usually `durationMs`. `0` or nothing removes it.
- `audioBadge`: `icon` is SVG. It only shows while Apple's Lossless mark does; `null` restores it.

## Popups, panels and pages

```js
Ampify.ui.popup.open(view)
Ampify.ui.popup.show(name, view)     // same name: updates in place
Ampify.ui.popup.close(name)          // named popups only
Ampify.ui.panel.register(id, view)   // a 380 px column on the right
Ampify.ui.panel.remove(id)
Ampify.ui.panel.onClose(id, fn)      // the user closed it; returns the unsubscribe
Ampify.ui.title.set(text)            // title of your panel, page and popup
Ampify.ui.title.get()
Ampify.ui.title.reset()              // back to the element's name
```

Popup names are lowercase letters, digits and dashes. Panels take the theme's corners.

## Pages

```js
Ampify.ui.page.register(path, view)  // permission ui.page, for apps
Ampify.ui.navigate(path)             // "/ampify/settings" opens Ampify's settings
```

An app's manifest `icon` adds no sidebar entry: call `sidebar.addItem` and `navigate`. An app that defines a global
`render()` gets it shown at `/<id>`. A page has a Back button and mounts anew at each visit, so keep lasting values
outside it. To open a sub-page, render it with `Ampify.ReactDOM.render(view, { page: "/<path>/item" })`, then navigate;
the Back arrow returns.

## Full screen

Permission `ui.fullscreen`.

```js
Ampify.ui.fullscreen.open(view)      // again: updates in place
Ampify.ui.fullscreen.close()
Ampify.ui.fullscreen.onClose(fn)     // returns the unsubscribe
Ampify.ui.applePlayer.open()         // Apple's own full-screen player
```

Your view starts 64 px from the top; give its root `valign: "stretch"` to fill the window. Escape closes it. Only one
element holds the screen: the last one to open it.

## Mini player and animated covers

```js
Ampify.ui.miniPlayer.open()          // Apple's mini player (since 1.6)
Ampify.ui.miniPlayer.close()         // the main window comes back
Ampify.ui.miniPlayer.toggle()
Ampify.ui.miniPlayer.set({ opacity, favorite, motion })     // null: Apple's window back
Ampify.ui.animatedCover.set({ video, playbar, fullscreen, mini, panel, always })  // null: still covers (since 1.6.2)
```

| Option | Value |
|---|---|
| `opacity` | 0.4 to 1; lower is raised to 0.4 |
| `favorite` | `true`: a star that favorites the song playing |
| `motion`, `video` | An MP4 address on `https://mvod.itunes.apple.com/`; others throw |
| `playbar`, `fullscreen`, `mini` | Where the video plays |
| `panel` | Also over the cover of the song playing (`src: "artwork"`) in Ampify's panels and pages (since 1.8.8) |
| `always` | `true`: also while Windows' animation effects are off (since 1.9.3) |

`animatedCover` needs `ui.playbar` for the play bar, `ui.fullscreen` for `fullscreen` and `mini`. Videos are muted, looped, and off
when Windows animations are off, unless `always` says otherwise. The last element to ask wins.

## A theme's artwork

```js
Ampify.artwork.play([{ at, scale, x, y, rotate, easing }])   // true when there is a layer to move (since 1.8.8)
Ampify.artwork.rest()                                        // back to rest
```

For the script of a theme only, without a permission. It moves the layers the theme draws with `content: artwork` on
`::before`, on top of their own `transform` and animations. See
[an example](../themes/effects.md#moving-the-artwork-from-a-script).

| Key | Value |
|---|---|
| `at` | When, in ms from now: -5000 to 10000. Negative for a pose already passed |
| `scale` | 0.5 to 2, 1 by default |
| `x`, `y` | -200 to 200 pixels |
| `rotate` | -45 to 45 degrees |
| `easing` | How it gets there: `linear` (by default), `ease`, `ease-in`, `ease-out`, `ease-in-out` |

- Up to 128 poses. Values past the limits are brought back to them; anything but a number throws.
- Windows plays the poses by itself, at the screen's rate. Give one or two bars ahead and call again before the end: a
  new list takes over from the pose on screen.
- After the last pose, on a pause, on a seek and when the script stops, the artwork goes back to rest.
- It stays still in pause, with Windows' animation effects off and at the Eco glass level.

## Nodes

A view is a tree of `{ type, ...attributes, children }`. Limits: 8 levels, 400 nodes (300 before 2.0), 500 characters per text (8000 for
an `icon`, 500 before 2.0). Use
`onClick` and `onChange` for functions. Updates match nodes by position or `key`.

| Node | Attributes |
|---|---|
| `stack`, `row`, `list` | `gap`, `children` |
| `grid` | `columns` (1 to 12, default 2), `gap` (0 to 1000); equal cells. Since 2.0: `minColumn`, `maxRows` |
| `layer` | Children stacked on top of each other |
| `card` | `title`, `subtitle`, `onClick`, `children` |
| `text` | `text`, `variant` (`title`, `subtitle`, `body`, `caption`), `onClick`, text styles |
| `button` | `label`, `icon` (SVG), `disabled`, `variant` (`primary`, `secondary`, `tertiary`), `onClick` |
| `toggle`, `checkbox` | `label`, `checked`, `disabled`, `onChange`. Since 2.0 a `toggle` with only a `tooltip` is the switch alone, named by it |
| `slider` | `label`, `min`, `max`, `step`, `value`, `unit`, `disabled`, `onChange` |
| `textfield` | `label`, `value`, `placeholder`, `disabled`, `onChange` |
| `dropdown` | `label`, `value`, `disabled`, `onChange`; children are `option` (`value`, `label`) |
| `tabs`, `tab` | `gap`; each `tab`: `label`, `selected`, `disabled`, `onClick` |
| `menu`, `item` | `label`, `disabled`; each `item`: `label`, `disabled`, `onClick`, no icon |
| `progress` | `value`, `max` (100), `label`; no `value`: it moves on its own |
| `spinner` | `size` (16 to 128, default 32), `label` |
| `divider` | A thin line |
| `image` | `src`, `label`, `onClick`, `fit` (`cover`, `contain`, `fill`), `cornerRadius`, `width`, `height` |
| `icon` | `icon` (SVG), `label`, `onClick`, `color` (since 2.0) |
| `lyrics` | `size`, `color`, `placeholder`, `onChange` (start in ms of a clicked line) |

- `image.src` is an https address, a file path, `"artwork"` (the song's cover, followed) or `"artwork:<id>"` (a queue
  entry's). Apple's covers (`mzstatic.com`) need no permission. Any other site needs `network:<host>` in the manifest:
  without it the image stays empty and the log names the host (since 2.0.3). A redirect is followed on the same host
  only, and the file is 8 MB at most. `http://` and network shares are refused.
- A `lyrics` node updates itself. Put it in a `stack` with a fixed `height` and let it `grow`.
- A `card`, `image`, `icon` or `text` with `onClick` also works with Tab, then Enter or Space.
- A `grid` with `minColumn: 200` shows as many columns as fit, `columns` at most, each at least 200 pixels wide. With
  `maxRows` it hides what goes past that many rows, so a shelf stays one line high in a small window (since 2.0).

| Attribute | On | Values |
|---|---|---|
| `tooltip`, `tooltipPlacement`, `tooltipDelay` | Any | Text; `top`, `bottom`, `left`, `right`; 0 to 10000 ms |
| `opacity`, `scale` | Any | 0 to 1; 0 to 10 |
| `transition` | Any | `"opacity 400ms"`, `"scale 0.3s"`, `"translation 200ms"`, `"all 300ms"`, comma list, `"none"`; 10 s max |
| `align`, `valign` | Any | `start`, `center`, `end`, `stretch`; `align` on text: `left`, `center`, `right` |
| `enter` | Any | How it arrives when first drawn: `rise`, `fade`, `grow-up`, `grow-right`, then a duration and a delay, as in `"rise 300ms 60ms"` (since 2.0) |
| `span` | A child of a `grid` | 1 to 12: that many columns and rows (since 2.0) |
| `grow` | Any | `true`: takes the space left in a `row` or `stack` (no effect in a `grid`) |
| `inert` | Any | `true`: no clicks, hover or focus, children included; still drawn |
| `background` | `stack`, `row`, `layer`, `card` | `#RRGGBB`, `#AARRGGBB`, `accent` (since 2.0), `acrylic`, `acrylic(#AARRGGBB, 0.6)`, `linear-gradient(#top, #bottom)` |
| `padding` | `stack`, `row`, `layer`, `card` | A number or `"top,right,bottom,left"` |
| `cornerRadius`, `width`, `height`, `minWidth`, `maxWidth` | Containers, `image` | Pixels |
| `ratio` | Containers, `image` | Its width over its height, kept at any width: `1.78` for 16:9 (since 2.0) |
| `size`, `weight`, `color` | `text` | 8 to 120 px; 100 to 900; `#RRGGBB`, or `accent` for the theme's (since 2.0) |
| `wrap`, `maxLines` | `text` | `false` for one line; 0 to 100 |

An attribute no node reads, such as `onclick` for `onClick`, is ignored; the log names it once (since 1.9.8).

`tooltipDelay` is checked but changes nothing on screen: Windows sets the delay of every tooltip itself.

## React and components

`Ampify.React` works like React without JSX and builds the nodes above. No class components.

```js
const { h, useState } = Ampify.React;

function Counter() {
  const [n, setN] = useState(0);
  return h("button", { label: "Clicks: " + n, onClick: () => setN(n + 1) });
}

Ampify.ready.then(() => Ampify.ReactDOM.render(h(Counter), "panel:counter"));
```

```js
Ampify.React.createElement(type, props, ...children)   // or Ampify.React.h
Ampify.React.Fragment
Ampify.React.isValidElement(value)
Ampify.React.cloneElement(element, props, ...children)
Ampify.React.Children.toArray(children)                // and map, forEach, count, only
Ampify.React.createContext(value)                      // { Provider, Consumer }
Ampify.React.memo(component)
Ampify.React.useState(initial)    // and useReducer, useEffect, useLayoutEffect, useRef, useMemo, useCallback
Ampify.React.useContext(context)
Ampify.hooks.usePlayer()          // live player state (player.read)
Ampify.hooks.useArtworkColor()    // colors of the cover playing, or null
Ampify.ReactDOM.render(element, target)
Ampify.ReactDOM.createRoot(target)                     // { render(element), unmount() }
Ampify.ReactDOM.unmountComponentAtNode(target)
```

Targets: `"panel:<name>"`, `"page:/<path>"`, `"popup:<name>"` or `"popup"`, `"fullscreen"`, each with its permission.
Unmounting a panel removes it.

- `div` becomes `stack`, `span` and `p` `text`, `h1` title text, `img` `image`, `select` `dropdown`, `ul` `list`, `hr`
  `divider`.
- Text, number and boolean props become attributes. `style`, objects and other functions are ignored.
- Handlers get `{ type: "click", id }` or `{ type: "change", id, value, target: { value, checked } }`.
- Over 50 renders in a row are stopped. A later render error keeps the previous tree.

`Ampify.components` has ready-made versions. All but `Divider` accept the tooltip attributes;
for example `Ampify.components.Tabs`.

| Component | Props |
|---|---|
| `Button`, `ButtonPrimary`, `ButtonSecondary`, `ButtonTertiary` | `label` or text child, `icon`, `disabled`, `variant`, `onClick` |
| `Toggle`, `Checkbox` | `label`, `value` or `checked`, `disabled`, `onChange(checked)` |
| `Slider` | `label`, `min`, `max`, `step`, `value`, `unit`, `disabled`, `onChange(number)` |
| `TextField` | `label`, `value`, `placeholder`, `disabled`, `onChange(text)` |
| `Dropdown` | `label`, `value`, `options` (texts or `{ value, label }`), `disabled`, `onChange(value)` |
| `Tabs` | `value`, `options`, `onChange(value)` |
| `Menu` | `label`, `disabled`, `items` (`{ label, disabled, onClick }`) |
| `ProgressBar`, `Spinner`, `Divider`, `Grid` | As the nodes above |
| `Card`, `List` | `title`, `subtitle`, `onClick`, box styles; `List` takes children |
| `Text` (`TextComponent`) | `text` or children, `variant`, `size`, `weight`, `color`, `align`, `wrap`, `maxLines` |
| `Tooltip` (`TooltipWrapper`) | `label` or `content`, `placement`, `delay`, children |
| `ConfirmDialog` | `isOpen`, `titleText`, `descriptionText`, `confirmText`, `cancelText`, `onConfirm`, `onClose` |

Render `ConfirmDialog` into a popup; `isOpen: false` closes it. Full example:
[`react-panel`](../../examples/react-panel/).
