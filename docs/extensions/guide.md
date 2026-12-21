---
title: Your first extension
description: Create an Ampify extension, see it live in Apple Music, and share it.
---

# Your first extension

You need Ampify installed, Apple Music open, and a terminal. The [examples](../../examples) are short: start from
`hello-extension` or `react-panel`.

## 1. Create it

```bash
ampify new extension my-extension
```

| File | What it holds |
|---|---|
| `manifest.json` | Id, name, author, version, the permissions the code needs, its settings |
| `main.js` | The code, run by Ampify's JavaScript engine inside Apple Music |

The starter adds a button to the playback bar that shows the song playing in a Windows notification.

## 2. See it live

```bash
ampify dev my-extension
```

Leave the terminal open: the extension restarts at every save. Click the "i" button at the right of the playback bar
to see the notification.

## 3. Change the code

`main.js` calls the `Ampify` object:

```js
Ampify.ui.playbar.addButton({
  label: "What is playing?",
  icon: "", // a Segoe Fluent Icons glyph (Info)
  onClick: () => {
    const { track } = Ampify.player.state();
    const album = Ampify.config.get("show-album") && track ? " - " + track.album : "";
    Ampify.notify({
      title: track ? track.title : "Nothing is playing",
      text: track ? track.artist + album : "Start a song in Apple Music.",
    });
  },
});
```

`show-album` is a setting declared in `manifest.json`. It shows in Ampify's settings, and changing it restarts the
extension:

```json
"settings": [
  {"key": "show-album", "label": "Show the album", "type": "toggle", "default": true}
]
```

Declare the permissions in the manifest: here `ui.playbar`, `player.read` and `notifications`. A call without its
permission throws `PermissionDenied`.

| To | Call | Permission |
|---|---|---|
| Add a button to the playback bar | `Ampify.ui.playbar.addButton({ label, icon, onClick })` | `ui.playbar` |
| Mark a stretch of the progress line for that button | `Ampify.ui.playbar.mark(id, from, to)` | `ui.playbar` |
| Add an entry to a song's, album's or playlist's menu | `Ampify.ui.menu.addItem("context", { label, onClick })` | `ui.menu` |
| Read the song playing | `Ampify.player.state()` | `player.read` |
| React when the song changes | `Ampify.player.on("trackchange", fn)` | `player.read` |
| Play, pause, skip | `Ampify.player.play()`, `pause()`, `next()` | `player.control` |
| Keep a value | `Ampify.storage.get(key, fallback)`, `Ampify.storage.set(key, value)` | `storage` |
| Call a web service | `Ampify.http.get(url)` | `network:<host>` |
| Show a notification | `Ampify.notify({ title, text })` | `notifications` |
| Show text in the user's language | `Ampify.i18n.define({ en: {...}, de: {...} })`, then `Ampify.i18n.t(key)` | none |

Everything else is in [the API pages](api.md). `ampify types` writes `ampify.d.ts` for completion in your editor.

For TypeScript or JSX, keep `"main": "main.js"` and add a `main.ts`, `main.tsx` or `main.jsx` next to it.
`ampify dev` and `ampify build` compile it with esbuild (`npm install -g esbuild`, or `--save-dev` in the folder). JSX
tags become `Ampify.React.createElement` calls. Only files inside the folder trigger a rebuild.

## 4. Follow what it does

```bash
ampify logs --follow
ampify test my-extension
```

The log shows your `Ampify.log` lines, errors and refused calls. `ampify test` runs `main.js` with a fake player and
network, and fails when a permission is missing. Check in Apple Music too.

## 5. Share it

Replace `your-github-username` in `manifest.json`, then:

```bash
ampify publish my-extension
```

It checks and tests the extension, then opens a pull request on the catalog. See [Publishing](catalog.md).

## An app

```bash
ampify new app my-app
ampify dev my-app
```

An app has a page of its own. The starter adds an entry at the bottom of Apple Music's sidebar that opens `/my-app`.
As in a Spicetify custom app, the page shows what the global `render()` returns, built with `Ampify.React`:

```js
const { h, useState } = Ampify.React;

function Page() {
  const [count, setCount] = useState(0);
  return h("stack", { gap: 12 },
    h("text", null, "Clicked " + count + " time(s)."),
    h("button", { label: "Click me", variant: "primary", onClick: () => setCount(count + 1) }));
}

globalThis.render = () => h(Page);
```

The page is drawn with Apple Music's own controls, so it follows the theme and light or dark mode ([nodes](api-interface.md#nodes)).
`Ampify.components` has them as React components
([components](api-interface.md#react-and-components)).

## From Spicetify

| Spicetify | Ampify |
|---|---|
| `Spicetify.Player` | `Ampify.player` |
| `Spicetify.Playbar.Button` | `Ampify.ui.playbar.addButton` |
| `Spicetify.ContextMenu.Item` | `Ampify.ui.menu.addItem("context", ...)` |
| `Spicetify.showNotification` | `Ampify.notify` |
| `Spicetify.LocalStorage` | `Ampify.storage` |
| `Spicetify.React`, `Spicetify.ReactDOM` | `Ampify.React`, `Ampify.ReactDOM` |
| `Spicetify.ReactComponent` | `Ampify.components` |
| Waiting for `Spicetify.Player` | `await Ampify.ready` |
