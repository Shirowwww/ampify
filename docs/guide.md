---
title: Customize Apple Music on Windows
description: Themes, Discord Rich Presence, Last.fm scrobbling, lyrics styles and listening stats for the Apple Music app on Windows, and how Ampify compares with Spicetify and Cider.
alternates: [en, fr]
---

# Customize Apple Music on Windows

Apple Music for Windows gives you few ways to change how it looks or what it does. Ampify adds themes, extensions
and a Marketplace to that app, the official one from the Microsoft Store. It runs on Windows 10 and 11, installs
without administrator rights, and is free for any non-commercial use. Its source is on
[GitHub](https://github.com/Shirowwww/ampify).

## Can I put a theme on Apple Music for Windows?

Yes, with Ampify. [Install it](getting-started.html), open Apple Music as usual, click **Ampify** at the bottom of
the sidebar and pick a theme in the Marketplace. It applies at once, without a restart.

The themes go from [Glass](market/glass.html), with the song's artwork behind clear panes, to
[Fluent](market/fluent.html), a Windows 11 look, or [Cupertino](market/cupertino.html), which looks like macOS.
[Palettes](market/palettes.html) recolours Apple Music with schemes such as Catppuccin, Nord, Dracula, Gruvbox,
Tokyo Night and Rosé Pine. Snippets add one change on top of any theme: [corners](market/round-corners.html), a
[lyrics style](market/lyrics-style.html), [artwork filters](market/artwork-filters.html) or a
[sidebar style](market/sidebar-style.html). The [Themes](themes.html) page shows them all.

## Does Spicetify work with Apple Music?

No. Spicetify only works with Spotify's desktop app. Ampify is the same idea for Apple Music: themes in CSS,
extensions in JavaScript, a Marketplace inside the app and a command line, `ampify`. Spicetify `color.ini` palettes
work in Ampify as they are, so a Spicetify colour scheme you like can come with you.

## How do I show Apple Music on Discord?

Switch on the [Discord presence](market/discord-presence.html) extension with Discord open. Your status then reads
"Listening to Apple Music", with the song's cover, title, artist and a progress bar. You choose what shows in the
member list and which buttons people see on your profile (Apple Music, song.link, YouTube Music, Spotify or a link
of your own).

## How do I scrobble Apple Music to Last.fm on Windows?

Switch on the [Last.fm scrobbler](market/scrobbler.html), allow Ampify on the Last.fm page that opens, and every
song you play is sent to your Last.fm profile. Plays that could not be sent wait and go out later.

## Can I change how lyrics look?

Yes. [Lyrics style](market/lyrics-style.html) sets how many lines show around the sung one, centred or on the left,
with the others blurred or sharp, on a dark or artwork background. The lyrics pane and Apple's full-screen player
both follow it.

## Can I see my listening stats?

The [Listening stats](market/listening-stats.html) page in the sidebar counts your hours, plays, top artists, songs
and albums, over all time or a period you pick. [Play history](market/play-history.html) lists what you played, and
[New releases](market/new-releases.html) shows the new music of the artists you listen to.

## What else can Ampify add?

- [AutoMix](market/automix.html) (beta): each song flows into the next like a DJ set.
- [Sing](market/sing.html): a karaoke mode that turns the singer's voice down while the music plays on.
- [Mini player](market/mini-player.html): Apple's mini player behind a shortcut, see-through if you like.
- [Sleep timer](market/sleep-timer.html), [A-B loop](market/ab-loop.html),
  [Playback speed](market/playback-speed.html) and [global shortcuts](market/keyboard-skip.html).
- [Hi-Res Lossless badge](market/hi-res-badge.html): Apple Music for Windows labels every lossless song "Lossless",
  even at 24-bit 192 kHz; this puts "Hi-Res Lossless" back above 48 kHz.
- [Volume percentage](market/volume-percentage.html), [Copy link](market/copy-link.html),
  [Bookmarks](market/bookmarks.html) and the rest of the [Marketplace](marketplace.html).

You can also [write your own](create.html): a theme is a few lines of CSS, an extension one JavaScript file.

## Ampify, Spicetify and Cider

| | Ampify | Spicetify | Cider |
|---|---|---|---|
| What it is | Themes and extensions for Apple Music's own app | Themes and extensions for Spotify's own app | A separate Apple Music player |
| Music service | Apple Music | Spotify | Apple Music |
| Systems | Windows 10 and 11 | Windows, macOS, Linux | Windows, macOS, Linux |
| Price | Free for non-commercial use | Free | Paid |
| Source code | On GitHub, PolyForm Noncommercial license | Open source, LGPL-2.1 | Closed since Cider 2 |

Ampify keeps Apple's player, so whatever Apple's app plays keeps playing the same way: lossless, Dolby Atmos,
lyrics, your library and its sync, and what Apple adds in its updates. Cider is a different app that plays Apple
Music through its own engine. Checked in December 2026.

## Is Ampify safe?

Ampify never writes into Apple Music's package and never touches its copy protection; uninstalling it gives you the
original app back. Every element of the Marketplace has its source on GitHub and is reviewed before it is listed,
and an extension shows the permissions it asks for before you switch it on.

The programs are not code-signed yet, so Windows Defender or SmartScreen may warn about a file: the launcher loads
Ampify's DLL into Apple Music, which some malware also does. Each release is scanned with Microsoft Defender before
it is published, and its SHA-256 is on the [release page](https://github.com/Shirowwww/ampify/releases/latest).

## What happens when Apple updates Apple Music?

Ampify loads on a new Apple Music version only if Apple's player still has what it needs; otherwise it stays off
and Apple Music opens as usual, without your theme, until an Ampify update brings it back. If Apple Music crashes or
freezes at start twice in a row, Ampify sits out the next start. Details are in
[Getting started](getting-started.html#safe-mode-and-new-apple-music-versions).

## How do I go back to the original Apple Music?

**Use Apple Music's look**, at the bottom of the themes in the Marketplace, brings back Apple's look. `ampify
restore` turns Ampify off, and uninstalling removes it. Each way back is in
[Getting started](getting-started.html#go-back-to-apple-music).

## Is there a Mac version, or one for iTunes?

No. Ampify works with the Apple Music app for Windows from the Microsoft Store only.
