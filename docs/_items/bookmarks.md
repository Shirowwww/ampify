---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "bookmarks"
title: "Bookmarks"
element: "extension"
tab: "extension"
shelf: "sharing"
version: "1.1.0"
author: "Shirowwww"
description: "Save songs, albums, artists and playlists from the context menu, or the exact moment of the song playing from the playback bar, like Spicetify's bookmark.js. Come back to them from the main menu."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/bookmarks-1.1.0.jpg"
tags: ["bookmark", "library"]
permissions: ["player.read", "player.control", "storage", "ui.menu", "ui.playbar", "ui.popup", "ui.sidebar", "network:music.apple.com"]
min_ampify: "2.0.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/bookmarks"
excerpt_separator: ""
---
{% raw %}
Keep a song, an album, an artist or a playlist, or the very second of a song you want to hear again.

## How to use it

- "Bookmark" in the menu of a song, album, artist or playlist saves it.
- The button in the playback bar saves the song playing, at the point it has reached.
- "Bookmarks" in the sidebar, or in Apple Music's main menu (the "..." next to its name), lists them, newest first. The
  entry of the sidebar can be turned off in the extension's settings.

In the list, a click on a moment plays the song from there. A click on anything else opens its page, and the cross
removes the bookmark. Past eight bookmarks, a search field finds one by its title or its artist.

A bookmark Apple Music gave no id for is kept by its name, but cannot be opened. At most 200 are kept, the oldest going
first. They stay on this PC.
{% endraw %}
