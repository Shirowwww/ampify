# Ampify documentation

Short guides to use Ampify, then to make your own themes and extensions.

New here? Read [Getting started](getting-started.md): five minutes, from the install to your first theme.

## Use Ampify

| Guide | What it covers |
|---|---|
| [Getting started](getting-started.md) | Install, pick a theme, add extensions, languages |
| [Update, turn off, uninstall](updates.md) | Automatic updates, and each way back to Apple's own look |
| [Troubleshooting](troubleshooting.md) | Ampify is off, antivirus warnings, songs that do not start, sending a report |
| [Common questions](guide.md) | Discord, Last.fm, lyrics, Spicetify and Cider |
| [The command line](cli.md) | What `ampify` does from a terminal |
| [All settings](settings.md) | Every key of `settings.txt` |

## Make a theme

| Guide | What it covers |
|---|---|
| [Create for Ampify](create.md) | The path from an idea to the Marketplace |
| [Your first theme](themes/guide.md) | A theme and a snippet in five minutes |
| [Theme files and selectors](themes/format.md) | `colors.ini`, `user.css`, variables, settings, snippets |
| [CSS properties](themes/properties.md) | Everything `user.css` can write, transitions and animations included |
| [Artwork, glass and effects](themes/effects.md) | The song's cover, acrylic, decorations, bars that follow the music |
| [Layouts](themes/layouts.md) | Floating panels, the playback bar's place, window sizes |
| [Element names](themes/names.md) | The names of Apple Music's zones, such as `.sidebar` and `.playbar` |
| [From Spicetify](themes/spicetify.md) | Bring a `color.ini` or a whole theme over |

## Make an extension or an app

| Guide | What it covers |
|---|---|
| [Your first extension](extensions/guide.md) | An extension, then an app, in five minutes |
| [API basics](extensions/api.md) | How elements run, permissions, settings, storage, errors |
| [API: player](extensions/api-player.md) | The song, the queue, lyrics, playback commands |
| [API: interface](extensions/api-interface.md) | Buttons, menus, panels, pages, React components |
| [API: audio](extensions/api-audio.md) | Levels, equalizer, Sing |
| [API: AutoMix](extensions/api-automix.md) | Mixing one song into the next |
| [API: services](extensions/api-services.md) | Web requests, Discord, shortcuts, clipboard, AirPlay |
| [Manifest](extensions/manifest.md) | The fields of `manifest.json` |
| [Publishing](extensions/catalog.md) | Put your element in the Marketplace |

## Work on Ampify itself

| Guide | What it covers |
|---|---|
| [Contributing](../CONTRIBUTING.md) | Project rules, and how to send a change |
| [Building](development/building.md) | Folders, builds, tests, packaging |
| [How it works](development/how-it-works.md) | Launcher, kernel, theme engine, JavaScript |
| [Testing](development/testing.md) | Unit tests, the Windows bench, debugging |
| [Offline bench](development/offline-bench.md) | Try a theme on a saved interface tree |
| [Changelog](../CHANGELOG.md) · [Credits](../CREDITS.md) | Version history, and the projects Ampify builds on |

## Where your data lives

Everything is in `%USERPROFILE%\Ampify`. Ampify never writes into Apple Music's own files.

| What | Where |
|---|---|
| Settings | `settings.txt`, `sidebar.json`, `home.json` |
| Themes, snippets, extensions, apps | `themes\`, `snippets\`, `extensions\`, `apps\` |
| What an extension saved | `storage\`, `output\` |
| Logs and reports | `logs\`, `reports\` |
| Backups and settings profiles | `backups\`, `profiles\` |
| Can be downloaded again | `cache\`, `downloads\`, `updates\`, `sing\` |
