---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "new-releases"
title: "New releases"
element: "app"
tab: "app"
shelf: "other"
version: "1.1.0"
author: "Shirowwww"
description: "Recent albums, EPs and singles from the artists you listen to, like Spicetify's New Releases. Checked once a day in Apple's public catalog; click a release to open it in Apple Music."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/new-releases-1.1.0.jpg"
tags: ["releases", "discovery"]
permissions: ["player.read", "storage", "ui.page", "ui.sidebar", "network:itunes.apple.com", "network:music.apple.com"]
min_ampify: "2.0.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/new-releases"
excerpt_separator: ""
---
{% raw %}
## How it works

The app remembers the 50 artists you listen to most on this PC. Once a day it asks Apple's public iTunes catalog for
their latest releases, and lists the ones of the last 30, 60 or 90 days, newest first. Only artist names go to Apple's
catalog, nowhere else.

## How to use it

Open "New releases" at the bottom of the sidebar. Click a release to open its page in Apple Music. The period and the
singles switch are at the top of the page.

The release shown in large is the one of the artist you play most, out of the last two weeks. "New" marks what came out
since your last visit, and "Coming soon", at the end of the page, what is already announced.
{% endraw %}
