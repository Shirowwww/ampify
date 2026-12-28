---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "ab-loop"
title: "A-B loop"
element: "extension"
tab: "extension"
shelf: "sound"
version: "1.1.1"
author: "Shirowwww"
description: "Loops a passage of the song playing, like Spicetify's Loopy Loop: the playback bar button marks its start, then its end, and the song goes back to the start each time it reaches the end."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/ab-loop-1.1.1.jpg"
tags: ["loop", "practice"]
permissions: ["player.read", "player.control", "ui.playbar"]
min_ampify: "1.3.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/ab-loop"
excerpt_separator: ""
---
{% raw %}
Loops a passage of a song, to learn a riff, a verse or a dance step.

## How to use it

1. While the song plays, press the loop button in the playback bar where the passage starts.
2. Press it again where the passage ends. The button lights up, and the song goes back to the start each time it
   reaches the end.
3. Press it a third time to stop. Moving to another song stops it as well.

The tooltip of the button says what the next press does and which passage loops. Marked the wrong way round, the two
points swap. A passage shorter than a second is not taken.
{% endraw %}
