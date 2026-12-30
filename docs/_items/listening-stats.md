---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "listening-stats"
title: "Listening stats"
element: "app"
tab: "app"
shelf: "other"
version: "1.2.0"
author: "Shirowwww"
description: "Your listening time, the artwork of what you play most, your days and hours, and a picture to share. The days, weeks and years count what plays on this PC; All time reads Apple Music's own counts, every device included."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/listening-stats-1.2.0.jpg"
tags: ["stats", "history"]
permissions: ["player.read", "library.read", "storage", "ui.page", "ui.popup", "clipboard.write", "fs.output", "ui.sidebar", "network:itunes.apple.com", "network:music.apple.com"]
min_ampify: "2.0.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/listening-stats"
excerpt_separator: ""
---
{% raw %}
## What the page shows

- Your listening time for the last 7 days, the last 4 weeks or since the start, and what changed since the week before.
- The artwork of what you play most: the more you listen, the larger it is.
- A chart of your listening day by day, and one hour by hour, with your best day.
- Your top artists, songs and albums. Each one opens its own page: its artwork, its plays and time, its songs, and a
  button that opens it in Apple Music.

**Share** makes a picture of it, square or tall for a story, in the colour of your choice. Copy it or save it.

## How it counts

**All time** reads Apple Music's own play counts in your library, on every device that syncs it. The 7 days and the 4
weeks count what plays on this PC: a song counts after 30 seconds of listening, once per play. Those counts stay in
Ampify's folder and never leave it.

## What leaves your PC

The names of your top artists, albums and songs go to Apple's catalogue, to find their artwork and their Apple Music
page. Nothing goes to a server of Ampify, and a picture you share stays on your PC until you send it yourself.
{% endraw %}
