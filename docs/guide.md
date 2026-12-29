---
title: Customize Apple Music on Windows
description: Themes, Discord Rich Presence, Last.fm scrobbling, lyrics styles and listening stats for the Apple Music app on Windows, and how Ampify compares with Spicetify and Cider.
alternates: [en, fr]
---

# Customize Apple Music on Windows

Ampify adds themes, extensions and a Marketplace to the Apple Music app from the Microsoft Store. It runs on Windows
10 and 11, needs no administrator rights, and is free for non-commercial use. The source is on
[GitHub](https://github.com/Shirowwww/ampify).

## Can I put a theme on Apple Music for Windows?

Yes. [Install Ampify](getting-started.html), open Apple Music, click **Ampify** at the bottom of the sidebar and pick a
theme. It applies at once.

[Glass](market/glass.html) puts the song's artwork behind clear panes, [Fluent](market/fluent.html) looks like Windows
11, and [Cupertino](market/cupertino.html) like macOS. [Palettes](market/palettes.html) adds color schemes such as
Catppuccin, Nord or Gruvbox. See them all on [Themes](themes.html).

Snippets add one change on top of any theme: [corners](market/round-corners.html),
[artwork filters](market/artwork-filters.html) or a [sidebar style](market/sidebar-style.html).

## Does Spicetify work with Apple Music?

No, Spicetify only works with Spotify. Ampify is the same idea for Apple Music: CSS themes, JavaScript extensions and
a Marketplace. Your Spicetify `color.ini` palettes work in Ampify as they are.

## How do I show Apple Music on Discord?

Open Discord and switch on [Discord presence](market/discord-presence.html). Your status reads "Listening to Apple
Music", with the cover, title, artist and a progress bar. You choose the buttons on your profile.

## How do I scrobble Apple Music to Last.fm on Windows?

Switch on the [Last.fm scrobbler](market/scrobbler.html) and allow Ampify on the Last.fm page that opens. Plays that
could not be sent go out later.

## Can I change how lyrics look?

Yes. [Lyrics style](market/lyrics-style.html) sets how many lines show, their alignment, the blur and the background.
It applies to the lyrics pane and to Apple's full-screen player.

## Can I see my listening stats?

Yes. [Listening stats](market/listening-stats.html) adds a page with your hours, a wall of the albums you play most, your
top artists and songs, and a picture of your year to share.

![The Listening stats page in Apple Music](assets/home/stats.webp)

[Play history](market/play-history.html) lists what you played, with a search.
[New releases](market/new-releases.html) shows new music from your artists.

## Can the full-screen player move with the music?

Yes. [Full-screen background](market/fullscreen-background.html) makes the background flow in the album's colors, or
keeps it plain. [Artwork on the beat](market/artwork-beat.html) makes the cover pulse, and
[Animated cover](market/animated-cover.html) plays the moving covers some albums have.

## What else can Ampify add?

- [AutoMix](market/automix.html): songs flow into each other as Apple's own AutoMix mixes them on a Mac.
- [Sing](market/sing.html): karaoke, with the singer's voice turned down.
- [Song panel](market/song-panel.html): lyrics, tempo, key and credits beside the page you are on.
- [Bookmarks](market/bookmarks.html): marks a moment of a song and plays it again from there.
- [Mini player](market/mini-player.html): Apple's mini player behind a shortcut.
- [Sleep timer](market/sleep-timer.html), [A-B loop](market/ab-loop.html),
  [playback speed](market/playback-speed.html) and [keyboard shortcuts](market/keyboard-skip.html).
- [Hi-Res Lossless badge](market/hi-res-badge.html): tells Hi-Res songs apart from plain Lossless ones.

The [Marketplace](marketplace.html) has the rest, and you can [write your own](create.html).

## Ampify, Spicetify and Cider

| | Ampify | Spicetify | Cider |
|---|---|---|---|
| What it is | Add-ons for Apple Music's own app | Add-ons for Spotify's own app | A separate Apple Music player |
| Systems | Windows 10 and 11 | Windows, macOS, Linux | Windows, macOS, Linux |
| Price | Free for non-commercial use | Free | Paid |
| Source code | PolyForm Noncommercial | LGPL-2.1 | Closed since Cider 2 |

With Ampify you keep Apple's player: lossless, Dolby Atmos, lyrics, your synced library and Apple's updates. Cider
plays Apple Music through its own engine. Checked in December 2026.

## Is Ampify safe?

Ampify never changes Apple Music's files and never touches its copy protection. Every Marketplace element has its
source on GitHub, is reviewed, and shows the permissions it asks for.

The programs are not code-signed yet, so Windows may warn you: Ampify loads a library into Apple Music, as some
malware does. Each release lists its SHA-256 on the
[release page](https://github.com/Shirowwww/ampify/releases/latest).
[What to do if Windows blocks it](troubleshooting.html#windows-or-an-antivirus-blocks-ampify).

## What happens when Apple updates Apple Music?

If the new version still has what Ampify needs, nothing changes. If not, Apple Music opens with its own look until an
Ampify update arrives. [More on this](troubleshooting.html#ampify-is-off).

## How do I go back to the original Apple Music?

To drop the theme, choose **Use Apple Music's look** in the Marketplace. `ampify restore` turns Ampify off, and
uninstalling removes it. [Each way back](updates.html#turn-ampify-off).

## Is there a Mac version, or one for iTunes?

No. Ampify only works with the Apple Music app for Windows from the Microsoft Store.
