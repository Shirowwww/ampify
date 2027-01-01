---
title: Privacy
description: What Ampify keeps on your PC, which servers it contacts and why. No account, no analytics, no server of its own.
---

# Privacy

Last updated: January 1, 2027.

Ampify has no account, no analytics, no ads and no server of its own. Its author receives nothing about you or what you
play. Your files stay on your PC, and some features contact the services listed here.

Apple Music keeps its own rules: see [Apple's privacy policy](https://www.apple.com/legal/privacy/).

## What stays on your PC

Everything is in `%USERPROFILE%\Ampify`: your settings, themes and extensions, backups, downloads, logs, and what each
extension saves. Play history and Listening stats keep their lists there. The logs can name songs you played.

**Export a report** masks your name, e-mail addresses and titles, then writes a zip on your PC. It goes nowhere unless
you attach it to an issue yourself. Look through it first: an extension may have logged something the masking misses.

The [local remote](extensions/api-services.md#local-remote) is off by default. Turned on, it only answers programs on
your PC that have its token.

## What Ampify contacts

A server you reach sees your IP address, as with any website.

| Service | When | What it is asked |
|---|---|---|
| GitHub | Once a day, and when you open the Marketplace or install something | The latest Ampify release, the catalog, previews and packages |
| Apple | When a feature needs the catalog: a sharper cover, an album or artist link, AutoMix, Sing | The song's catalog number or a name, and your country's store |
| GitHub, PyPI and NVIDIA | When you download Sing's files | The model and the libraries it runs on |

Ampify does not add your Apple Account to its catalog requests. Sing and AutoMix work on your PC: the sound is never sent.

GitHub counts how many times a file is downloaded. The Marketplace shows those totals; they say nothing about who
installed what. [GitHub's privacy statement](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement)
covers what it logs.

## Extensions that share more

None of these runs until you turn it on.

**Discord presence** gives the song, artist, album and cover to the Discord app on your PC, which shows them on your
profile. To find covers and links, it searches Apple's catalog, then Deezer. Discord only shows pictures that are online, so:

- The cover of a song outside the catalog, such as your own file, is uploaded to a free image host: envs.sh, x0.at or
  Litterbox. Anyone with the link can open it until the host deletes it, from a few days to a few months later. Turn off
  **Put your own covers online** to stop this.
- Animated covers, off by default, go to the same hosts or to pomf.lain.la, which keeps them. They are Apple's own artwork.

**Last.fm scrobbler** sends the song, artist, album, length and time of each play to the Last.fm account you connect, and
looks up some artists at Apple. Your Last.fm password is typed on Last.fm's page, never in Ampify, which keeps a
session key on your PC. You can revoke it in your Last.fm settings.

**Import playlists** reads the playlist you paste from Spotify, Deezer or YouTube Music, without your account there, then looks
its songs up at Apple and, for some, at Deezer. A playlist you keep up to date is read again every 6 hours. A file you open is
read on your PC.

**Spotify follows** tells the Spotify app of your PC which song to play. Those plays go to your Spotify account, as if you
had started them yourself.

**New releases, Listening stats, Play history and Animated cover** ask Apple's catalog about artists, albums or songs.

Extensions by other authors can have their own rules. Each one names the servers it exchanges data with, the Marketplace
shows them before you install it, and Ampify refuses the others. Since 2.0.3, the pictures it displays can only come from
Apple, from those servers or from your PC.

## Turn it off or delete it

- Set **Settings > Ampify > Advanced > Ampify updates** to **Never**, and Ampify stops looking for its own releases.
  Elements from the Marketplace still follow the catalog once a day while you have any installed.
- Turn off or remove an extension, and its requests stop.
- Close Apple Music and delete `%USERPROFILE%\Ampify`, or tick the box that deletes your files when you
  [uninstall](updates.md#uninstall), and everything Ampify kept is gone.

What you sent to Discord, Last.fm or an image host is theirs to delete.

## This website

It is hosted by GitHub Pages, sets no cookies and has no analytics. It loads one script from jsDelivr and reads the
catalog from GitHub, so both see your IP address.

## Questions and changes

Ask in an [issue](https://github.com/Shirowwww/ampify/issues). Issues are public: leave personal details out. This page's
past versions are [on GitHub](https://github.com/Shirowwww/ampify/commits/main/docs/privacy.md).
