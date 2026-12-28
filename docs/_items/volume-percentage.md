---
# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.
item_id: "volume-percentage"
title: "Volume percentage"
element: "extension"
tab: "snippet"
shelf: "playbar"
version: "1.0.2"
author: "Shirowwww"
description: "Shows Apple Music's volume as a percentage in the playback bar, next to the volume button, as Spicetify's Volume Percentage does."
preview: "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/packages/volume-percentage-1.0.2.jpg"
tags: ["volume", "playbar"]
permissions: ["player.read", "ui.playbar"]
min_ampify: "1.3.0"
source: "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/volume-percentage"
excerpt_separator: ""
---
{% raw %}
## How it works

The percentage is what Apple Music's slider shows. It only reads the volume: change it with Apple Music's own slider.
It shows the volume as soon as Apple Music opens, and follows every change, from the slider or from elsewhere.
{% endraw %}
