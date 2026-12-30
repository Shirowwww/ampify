---
title: Manifest
description: Every field of manifest.json, the settings an element can declare, translations and validation.
---

# Manifest

Every extension, theme, app or snippet is a folder with a `manifest.json`. The folder's name is its id.

```json
{
  "$schema": "../../schemas/manifest.schema.json",
  "id": "hello-extension",
  "name": "Hello",
  "version": "0.1.0",
  "kind": "extension",
  "author": "Shirowwww",
  "description": "Writes to the log and keeps a launch counter.",
  "kitApi": "1.0",
  "main": "main.js",
  "permissions": ["storage"]
}
```

The [schema](../../schemas/manifest.schema.json) has every rule.

## Common fields

| Field | Required | Rule |
|---|---|---|
| `id` | yes | `[a-z0-9][a-z0-9-]{1,39}`, equal to the folder name |
| `name` | yes | 1 to 60 characters |
| `version` | yes | The element's own `MAJOR.MINOR.PATCH` |
| `kind` | yes | `extension`, `theme`, `app` or `snippet` |
| `author` | yes | A GitHub id |
| `description` | yes | 1 to 300 characters |
| `kitApi` | yes | `MAJOR.MINOR` of the API, such as `1.0` |
| `minAmpify` | no | Oldest Ampify release it runs on, such as `1.3.0`; the catalog hides it from older ones |
| `translations` | no | Name, description and labels in other languages ([below](#translations)) |
| `homepage` | no | An `https://` URL |
| `license` | no | 1 to 64 characters |
| `tags` | no | Up to 5 unique `[a-z0-9][a-z0-9-]{0,19}`; `developer` lists it in the Developers tab. `player`, `playbar`, `artwork`, `lyrics`, `window`, `sound`, `queue` or `sharing` puts a snippet or an extension in that group, and `look` lists an extension that only changes what is shown with the snippets |
| `preview` | no | A `.png`, `.jpg` or `.jpeg` at the root, 2 MB at most, for the Marketplace |
| `appVersions` | no | Up to 16 Apple Music versions it was tested on |
| `permissions` | no | Up to 32 [permissions](api.md#permissions), shown before activation |
| `processes` | no | `ui`, `engine` or both, default `["ui"]` ([processes](api.md#processes)) |

## Fields by kind

| Field | Extension | App | Theme | Snippet | Rule |
|---|---|---|---|---|---|
| `main` | required | required | optional | no | A `.js` file at the root |
| `type` | optional | optional | optional | no | `script` (default) or `module` ([ES modules](api.md#several-files-es-modules)) |
| `icon` | no | optional | no | no | An `.svg` file |
| `colors` | no | no | or `resources` | no | An `.ini` file of color schemes |
| `defaultScheme` | no | no | optional | no | The default scheme |
| `playbar` | no | no | optional | no | `top` (default), `bottom` or `centred` ([layouts](../themes/layouts.md#the-playback-bars-place)) |
| `accent` | no | no | optional | no | `artwork`: the accent follows the song (since 1.3.3, [format](../themes/format.md#the-users-choices)) |
| `resources` | no | no | or `colors` | or a `user.css` | A `.xaml` resource dictionary |
| `settings` | optional | no | optional | optional | See [below](#settings) |

A theme needs `colors` or `resources`; a snippet needs `resources` or a `user.css`. Named files sit at the root (no
subfolder, `../` or leading dot). Subfolders may hold files that `main` imports. Symbolic links are refused.

## Settings

Extensions, themes and snippets can declare up to 24 settings (16 before Ampify 2.0.0). They show in Ampify's settings and on the element's page
in the Marketplace, with a search over labels and descriptions.

```json
"settings": [
  {"key": "show-album", "label": "Show the album", "type": "toggle", "default": true},
  {"key": "position", "label": "Position", "type": "choice", "options": ["Left", "Right"], "default": "Left"},
  {"key": "size", "label": "Text size", "type": "number", "min": 8, "max": 32, "default": 14}
]
```

| Member | Rule |
|---|---|
| `key` | `[a-z0-9][a-z0-9-]{0,31}`, unique, not `enabled` |
| `label` | 1 to 60 characters |
| `type` | `toggle`, `choice`, `text`, `number` or `shortcut` (since 2.0.0: set `minAmpify` to `2.0.0`, older releases refuse it) |
| `default` | Boolean, one of the `options`, text of 200 characters at most, a number in range, or the keys of a [shortcut](#shortcuts) |
| `options` | Choice only: 2 to 20 different texts of 1 to 40 characters |
| `min`, `max` | Number only, optional |
| `group` | Optional heading, 1 to 40 characters |
| `description` | Optional line under the label, 1 to 200 characters |
| `playbar` | Theme choice only (since 1.7.0): maps options to the [playback bar's place](../themes/layouts.md#the-playback-bars-place) |

Text defaults and options are one line with no space at either end. Settings without a `group` come first, then each
group in the order it is first declared.

An extension reads them with `Ampify.config.get(key)`, stored as `extensions.<id>.<key>`. A theme uses
`var(--setting-<key>)` and `@setting` ([theme settings](../themes/format.md#theme-settings)).

With six settings or more, users also get a search box, a reset per setting and for all, and export and import through
the clipboard. A reset follows your `default`, even if a later version changes it. Import refuses a whole file that does
not match the declared settings.

### Shortcuts

```json
{"key": "skip", "label": "Next track", "type": "shortcut", "default": "Ctrl+Alt+Right"}
```

Users press the keys they want on Ampify's settings page. The value is a text, empty for none. It is written one way:
`Ctrl`, `Alt`, `Shift` and `Win` in that order, then a letter, a digit, `F1` to `F24`, `Left`, `Right`, `Up`, `Down`,
`Space`, `Enter`, `Escape`, `Tab`, `Backspace`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`, `MediaPlayPause`,
`MediaNextTrack`, `MediaPreviousTrack` or `MediaStop`. Only function and media keys go without a modifier.

```js
const keys = Ampify.config.get("skip");
if (keys) Ampify.keyboard.bind(keys, () => Ampify.player.next());
```

`bind` throws when another program holds the keys: catch it, so the rest of the extension still starts. See
[`keyboard-skip`](../../examples/keyboard-skip/).

## Translations

`name`, `description` and labels are in English. Add other languages under `translations`.

```json
"translations": {
  "de": {
    "name": "Läuft gerade",
    "description": "Eine Taste, die den Vollbild-Player öffnet.",
    "settings": {"position": "Position"},
    "options": {"Left": "Links", "Right": "Rechts"}
  }
}
```

| Member | Rule |
|---|---|
| language key | `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` or `ko`; others are refused |
| `name`, `description` | Required, same lengths as in English |
| `settings` | Label per setting `key`, 1 to 60 characters |
| `options` | Text per choice value, 1 to 60 characters; the stored value stays English |
| `groups` | Heading per group name, 1 to 40 characters |
| `settingDescriptions` | Description per setting `key`, 1 to 200 characters |

> [!NOTE]
> The public catalog's index leaves `translations` out; the archive's manifest keeps them. See
> [compatibility](catalog.md#compatibility).

## Validation

```bash
ampify validate <folder>
```

It checks the schema (unknown fields are refused), the id, `kitApi`, the fields of each kind, the files and the settings,
like [tools/validate.py](../../tools/validate.py). Apple Music checks again at load. A key written twice only warns:
write each key once.
