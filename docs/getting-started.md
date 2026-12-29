---
title: Getting started
description: Install Ampify on Windows, pick a theme for Apple Music, add extensions and choose your language.
---

# Getting started

Install Ampify, open Apple Music as usual, and pick a theme in the Marketplace.

You need Windows 10 or 11 (x64), and Apple Music from the Microsoft Store, signed in. Ampify never asks for your
Apple ID and never changes Apple Music's own files.

## Install

Close Apple Music first, also from the notification area next to the clock. Then choose one of the two ways.

**With PowerShell.** Open it from the Start menu, paste this line and press Enter:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

It downloads the latest release, checks it and starts the installer.

**With the zip.**

1. Download `ampify-<version>-windows-x64.zip` from the
   [latest release](https://github.com/Shirowwww/ampify/releases/latest).
2. Right-click it, **Extract All**. The installer does not work from inside the zip.
3. Double-click `ampify_setup.exe` in the new folder.

> [!NOTE]
> If Windows shows "Windows protected your PC", click **More info**, then **Run anyway**: Ampify is not code-signed yet.
> Another message? See [Troubleshooting](troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Open Apple Music

Use its usual icon: Ampify loads with it. You will find:

- **Ampify** at the bottom of the sidebar: the Marketplace;
- **Ampify** in Apple Music's Settings, under Advanced: Ampify's settings;
- a **Now Playing** button at the right of the playback bar: the full-screen player (Escape closes it).

## Pick a theme

The first time Apple Music opens, Ampify shows its look and five themes: pick one, or keep Apple's. To change later:

1. Click **Ampify** in the sidebar.
2. Under **Themes**, click **Install** on the one you like. It is in use at once.
3. If the theme has several color schemes, such as Dark and Light, pick one in its menu.

![The Marketplace in Apple Music: the elements in front, then the themes](assets/home/market.webp)

| Word | What it means |
|---|---|
| Theme | Changes how Apple Music looks. One at a time |
| Snippet | One small visual change, on top of any theme |
| Extension | Adds a feature |
| App | Adds a page to the sidebar |

**Turn off**, on the theme in use, brings Apple's look back.

## Add extensions

Install them from the Marketplace. An extension that needs a permission shows it before you accept.

Good ones to start with: [Discord presence](https://shirowwww.github.io/ampify/market/discord-presence.html), [AutoMix](https://shirowwww.github.io/ampify/market/automix.html),
[Listening stats](https://shirowwww.github.io/ampify/market/listening-stats.html) and [Sing](https://shirowwww.github.io/ampify/market/sing.html).

Three things come with Ampify, in **Settings > Ampify > Sound and extensions**:

| Setting | What it does |
|---|---|
| Playback guard | Restarts a song Apple Music leaves stuck. On from the start |
| Level Dolby Atmos songs | Brings quiet Dolby Atmos songs to the loudness of the others. Off from the start |
| Dolby Atmos on each output | Stereo on your speakers and Dolby Atmos on your headphones, for instance |

## Change the settings

Open Apple Music's **Settings > Ampify**. A change applies at once, and the search box looks through every tab.

| Tab | What you find there |
|---|---|
| Look | The theme and its variants, accent color, playback bar, sidebar, corners, snippets |
| Behaviour | What Apple Music does when you close it or click an album |
| Full screen | The full-screen player and its lyrics |
| Sound and extensions | A switch per extension, with its settings |
| Advanced | Network, reliability, updates and help |

In **Look**, a small window shows what each choice does as the pointer passes over it. Click to keep it, and **Undo** gives
the last one back.

![The Look tab: the themes with their pictures, and the small window that shows each choice](assets/home/look.webp)

## Choose the language

Ampify follows the language of Windows. It speaks English, French, German, Spanish, Portuguese, Russian, Japanese,
Simplified Chinese, Italian and Korean. To force one, run this in a terminal, then restart Apple Music:

```
ampify config language de
```

Use `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` or `ko`; `ampify config language ""` follows Windows again.

## Go back to Apple Music

Turn the theme off, switch Ampify off for a while, or uninstall it:
[Update, turn off, uninstall](updates.md#turn-ampify-off) has each way.

## Safe mode and new Apple Music versions

If Ampify seems gone one day, it turned itself off to protect Apple Music. See
[Ampify is off](troubleshooting.md#ampify-is-off).
