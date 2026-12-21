---
title: Create
description: Make a theme, a snippet or an extension for Ampify, see it live in Apple Music, and share it in the catalog.
---

# Create for Ampify

A theme is a folder with a few text files. An extension is one JavaScript or TypeScript file and a manifest. You need
Ampify, Apple Music and a terminal. There is nothing to compile and no account to create.

1. **Start from a working element.**
   `ampify new theme my-theme` (or `extension`, `snippet`, `app`) writes a starter in the current folder. It already
   runs.

2. **See it live.**
   `ampify dev my-theme` turns it on and reloads it each time you save, without restarting Apple Music.

3. **Find what to style.**
   Apple Music's zones have stable names, such as `.sidebar`, `.playbar` or `.track-row`
   ([full list](themes/names.md)). For anything else, run `ampify devtools`, then `ampify inspect`.

4. **Shape it.**
   Colors go in `colors.ini`, everything else in `user.css`. A theme can offer its own settings. See
   [the theme format](themes/format.md).

5. **Or add behaviour.**
   Extensions use the `Ampify` API: player, menus, panels, storage and more. People see the permissions before they
   install. See [the extension guide](extensions/guide.md) and [the API](extensions/api.md).

6. **Check it.**
   `ampify validate my-theme` applies the same rules as the catalog.

7. **Share it.**
   `ampify publish my-theme` opens a pull request on the
   [public catalog](https://github.com/Shirowwww/ampify-catalog) for you. Once merged, it shows in the Marketplace and
   in [the gallery](themes.html). See [the five steps](extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## One way for each thing

Themes, snippets and extensions share their tools.

| To... | Use |
|---|---|
| Offer settings | The manifest's [`settings`](extensions/manifest.md#settings) |
| Translate the name, description and settings | The manifest's `translations` |
| Follow where the playback bar is | `@setting bar-position` |
| Use the colors of the cover playing | `--art-1` to `--art-3` in CSS, `Ampify.color.playing()` in JavaScript |
| Build an interface | `Ampify.ui` [nodes](extensions/api-interface.md#nodes), or `Ampify.React` |

[What a theme passes on](themes/layouts.md#what-snippets-and-extensions-read) to snippets and extensions.

## Coming from Spicetify

A Spicetify `color.ini` works as it is. The `user.css` needs Ampify's names instead of Spotify's classes.
[What carries over](themes/spicetify.md).

## Licenses

Ampify is under the PolyForm Noncommercial License 1.0.0: free for any use except commercial, with credit kept.

What you make with Ampify's documented formats and API is yours, under the license you choose, commercial or not. The
starters from `ampify new` and the examples are under the MIT license.

## Go further

- [Make a theme in five minutes](themes/guide.md)
- [Theme format](themes/format.md), [properties](themes/properties.md), [effects](themes/effects.md) and
  [layouts](themes/layouts.md)
- [Write an extension](extensions/guide.md) and [its manifest](extensions/manifest.md)
- [The command line](cli.md)
