---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "bookmarks"
title: "Bookmarks"
element: "extension"
tab: "extension"
shelf: "sharing"
version: "1.0.3"
author: "Shirowwww"
description: "Save songs, albums, artists and playlists from the context menu, or the exact moment of the song playing from the playback bar, like Spicetify's bookmark.js. Come back to them from the main menu."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/bookmarks-1.0.3.jpg"
tags: ["bookmark", "library"]
permissions: ["player.read", "player.control", "storage", "ui.menu", "ui.playbar", "ui.popup", "network:music.apple.com"]
min_ampify: "1.3.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/bookmarks"
excerpt_separator: ""
---
{% raw %}
## How to use it

- "Bookmark" in the menu of a song, album, artist or playlist saves it.
- The button in the playback bar saves the song playing, at the point it has reached.

"Bookmarks" in Apple Music's main menu (the "..." next to its name) lists them, newest first. Each one can be removed.

- "Open" on a saved song, album, artist or playlist opens it in Apple Music.
- "Open" on a saved moment jumps to that point when the song is playing now. Otherwise it opens the song in Apple Music, when Apple Music gave its id.

An item Apple Music gives no id for is still saved by its name, but cannot be opened. At most 200 bookmarks are kept, the oldest going first. They stay on this PC.
{% endraw %}
