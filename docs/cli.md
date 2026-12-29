---
title: The command line
description: Every ampify command, to install themes and extensions for Apple Music, change settings, update and diagnose.
---

# The `ampify` command line

Everything the Marketplace does, and the tools to make your own elements, from a terminal.

```
ampify install glass                     install a theme from the Marketplace
ampify theme set glass --scheme Light    use it
ampify install sleep-timer               install an extension
ampify extension enable sleep-timer      switch it on
ampify doctor                            check that everything is in order
```

`ampify help <command>` explains one command. `ampify` never writes into Apple Music's own files.

## Themes, extensions and apps

| Command | What it does |
|---|---|
| `ampify list` | Every installed element and its state |
| `ampify market` | What the Marketplace offers |
| `ampify install <id>` | Installs an element, after showing its permissions |
| `ampify update <id>` | Updates one element |
| `ampify update --elements` | Updates all of them |
| `ampify remove <id>` | Removes an element, after a backup |
| `ampify theme list` | Installed themes |
| `ampify theme set <id> [--scheme <name>]` | Uses a theme |
| `ampify theme clear` | Back to Apple Music's own look |
| `ampify extension list` / `enable <id>` / `disable <id>` | Extensions |
| `ampify snippet list` / `enable <id>` / `disable <id>` | Snippets |
| `ampify app list` / `enable <id>` / `disable <id>` | Apps |

## Settings

| Command | What it does |
|---|---|
| `ampify config` | Prints every setting |
| `ampify config <key> [value]` | Prints or changes one ([all keys](settings.md)) |
| `ampify config extensions +<id>` | Turns an extension on, `-<id>` turns it off |
| `ampify settings <kind> <id> [key] [value]` | Shows or changes the settings of a theme, snippet or extension |
| `ampify path [name]` | Where things are: `kit`, `settings`, `logs`, `themes`... |
| `ampify config --dir` | Opens the Ampify folder |

## Ampify itself

| Command | What it does |
|---|---|
| `ampify version` | Ampify's version |
| `ampify apply` | Turns Ampify on, and applies your changes |
| `ampify restore` | Turns Ampify off until the next `apply` |
| `ampify launch` (or `auto`) | Applies, then starts Apple Music |
| `ampify update [--check] [--apply]` | Downloads the latest release. `--check` only looks, `--apply` installs it (Apple Music closed) |
| `ampify install-kit <version> [--apply]` | Installs a given release, even an older one |
| `ampify versions list` / `ampify versions update` | The Apple Music versions tested with Ampify, from this PC or downloaded again |
| `ampify uninstall` | Opens the uninstaller ([options](updates.md#uninstall)) |

## Backups and problems

| Command | What it does |
|---|---|
| `ampify doctor` | Checks Ampify and Apple Music. Exit code 1 on an error |
| `ampify logs [count] [--follow]` | The last lines of each log |
| `ampify report [file.zip]` | An anonymised zip to attach to an issue |
| `ampify backup` / `ampify backup list` | Saves your settings, your elements and what they saved, or lists the backups |
| `ampify restore --backup <name>` | Puts a backup back |
| `ampify profile list` / `save` / `use` / `delete <name>` | Copies of your settings to switch between |
| `ampify export <file.zip>` / `ampify import <file.zip>` | Moves everything to another PC: settings, elements, play history, statistics, bookmarks. Sign-ins and tokens stay on this one. `import` backs up what is there first, and keeps an element that is newer here |
| `ampify sing status` | The files of Sing's Studio quality and the engine in use |
| `ampify sing install [standard\|precise\|cuda\|tensorrt]` / `ampify sing remove` | Downloads or deletes them. Sing downloads what it needs by itself |

## Make your own

| Command | What it does |
|---|---|
| `ampify new <extension\|theme\|snippet\|app> <id>` | Writes a working starter |
| `ampify dev <folder>` | Installs it and reloads it at each save |
| `ampify validate <folder>` | Checks the manifest and files with the Marketplace's rules |
| `ampify test <folder>` | Runs `main.js` with a fake player. Fails on a missing permission |
| `ampify build <folder> [file.zip]` | Writes the zip and its catalog entry |
| `ampify publish <folder>` | Opens the pull request on the [catalog](extensions/catalog.md) |
| `ampify types [file]` | Writes `ampify.d.ts` for completion in your editor |
| `ampify theme check <folder>` / `theme watch <folder>` | Lists each refused rule with its line, once or at each save |
| `ampify theme import <folder\|zip\|address> [id]` | Brings in a [Spicetify theme](themes/spicetify.md) |
| `ampify devtools` | Saves the tree of the page on screen; `ampify inspect --tree` prints it |
| `ampify devtools pick` | Names the element under the pointer after 4 seconds |
| `ampify inspect <folder>` | The manifest, permissions and files of an element |
| `ampify watch` | Applies again at each change |

`ampify theme replay`, `ampify theme diff`, `ampify theme scrub` and `ampify theme names` belong to the
[offline bench](development/offline-bench.md).

## Options

| Option | Effect |
|---|---|
| `--yes`, `-y` | Answers yes to every question |
| `--dry-run` | Shows what would happen: `apply`, `launch`, `restore`, `uninstall`, `import`, `publish`, `devtools` |
| `--scheme <name>` | Color scheme, for `theme set`, `check` and `watch` |
| `--delete-data` | With `uninstall`, deletes your themes and settings too |
| `--json` | With `market`, prints JSON |
| `--tree` | With `report`, adds the interface tree |
| `--kit-dir <folder>` | Another Ampify folder |
| `--catalog <source>` | Another catalog: a file, `file://` or `https://` |
| `--max-cycles <n>` | Stops `dev`, `watch` or `logs --follow` after n passes |

Commands without arguments can follow each other: `ampify backup apply launch`. Exit codes: `0` success, `1` failure,
`2` wrong usage.

## Used by Ampify itself

You do not need these; they are listed so nothing is hidden.

| Command | Who runs it |
|---|---|
| `ampify update --auto` | The launcher, once a day. Its output is in `logs\update.log` |
| `ampify notice safe-mode` / `notice version <v>` / `notice exports <v>` | The launcher, to say why Ampify is off |
| `ampify market seen <id>` / `ampify market readme <id>` | The Marketplace |

A running Apple Music hears about changes through `reload.txt`, where `ampify` adds a line such as `restart <id>`
(`app:<id>` for an app). The kernel reads it twice a second.
