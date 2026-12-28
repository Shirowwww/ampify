---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "listening-stats"
title: "Listening stats"
element: "app"
tab: "app"
shelf: "other"
version: "1.1.3"
author: "Shirowwww"
description: "Your top artists and songs and your listening time, like Spicetify's Stats. By default from Apple Music's own play counts, all your devices included; the last 7 days, the last 4 weeks and since the start count what plays on this PC."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/listening-stats-1.1.3.jpg"
tags: ["stats", "history"]
permissions: ["player.read", "library.read", "storage", "ui.page", "ui.sidebar", "network:itunes.apple.com", "network:music.apple.com"]
min_ampify: "1.3.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/listening-stats"
excerpt_separator: ""
---
{% raw %}
## What the page shows

- Apple Music's own play counts, from your library (every play it knows of, on every device that syncs it), or
  Ampify's counts for the last 7 days, the last 4 weeks or since the start.
- Listening time, plays, songs and artists for the chosen period.
- A chart of your listening day by day, and one hour by hour.
- Your top artists, songs and albums. Each one opens its own page: its artwork, its plays and time, its songs, and a
  button that opens it in Apple Music.

## How it counts

A song counts as a play after 30 seconds of listening, once per play. The counts stay in Ampify's folder on this PC
and never leave it.

## What leaves your PC

The page of an artist, album or song sends its name to Apple's public iTunes Search API, to find its artwork and its
Apple Music link. Nothing goes to a server of Ampify.
{% endraw %}
