---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "display-equalizer"
title: "Animated equalizer"
element: "snippet"
tab: "snippet"
shelf: "playbar"
version: "1.2.4"
author: "Shirowwww"
description: "An equalizer that moves with the music: bars, a line, a ring or mirrored bars. Its settings choose where it goes (the song's display, the artwork, the whole playback bar or the page background), its shape, how many bars, how high and how strong it shows, its colour, and thin or thick bars."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/display-equalizer-1.2.4.jpg"
tags: ["decoration", "gif"]
permissions: []
min_ampify: "2.0.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/display-equalizer"
excerpt_separator: ""
---
{% raw %}
## Settings

In the Ampify card (Apple Music's Settings, Playback), while the snippet is on:

- **Where**: the right or left end of the song's display, across the whole display, on the artwork, along the whole
  playback bar, or at the bottom of the page.
- **Shape**: bars, a smooth line, a ring, or bars mirrored from the middle (the low notes in the centre).
- **Number of bars**: from 2 to 32.
- **Height**: how high the bars may reach, from 10% to 100%.
- **Opacity**: 100% is the strength each place is made for (faint behind text, clear on the artwork); lower it to
  make the equalizer quieter.
- **Colour**: taken from the artwork, the accent colour, or white (dark ink on a light theme, where white would not
  show).

A theme with an equalizer of its own in the display (Console, with its equalizer on) keeps it: the snippet then shows
only in the places outside the display's own slot (on the artwork, along the playback bar, at the bottom of the page).
Turn the theme's equalizer off to have the snippet's in the display.

The bars rest low while the song is paused. An Ampify older than 1.3 shows an animated picture at the right end
instead.
{% endraw %}
