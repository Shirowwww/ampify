---
title: Documentation
description: Guides to install Ampify, pick a theme for Apple Music on Windows, fix a problem, and make your own themes and extensions.
wide: true
---

# What do you want to do?

<div class="doors">
  <a href="{{ '/getting-started.html' | relative_url }}"><img src="{{ '/assets/home/market-800.webp' | relative_url }}" alt="" width="800" height="450"><strong>Install Ampify and pick a theme</strong><span>Five minutes, no administrator rights.</span></a>
  <a href="{{ '/create.html' | relative_url }}"><img src="{{ '/assets/home/palettes-800.webp' | relative_url }}" alt="" width="800" height="450"><strong>Make your own</strong><span>A theme is a few lines of CSS, an extension one JavaScript file.</span></a>
  <div>
    <strong>Fix something</strong>
    <ul>
      <li><a href="{{ '/troubleshooting.html#ampify-is-off' | relative_url }}">Ampify is off</a></li>
      <li><a href="{{ '/troubleshooting.html#windows-or-an-antivirus-blocks-ampify' | relative_url }}">Windows or an antivirus blocks it</a></li>
      <li><a href="{{ '/troubleshooting.html#a-song-does-not-play' | relative_url }}">A song does not play</a></li>
      <li><a href="{{ '/troubleshooting.html#apple-music-crashes' | relative_url }}">Apple Music crashes</a></li>
      <li><a href="{{ '/updates.html#turn-ampify-off' | relative_url }}">Go back to Apple's own look</a></li>
      <li><a href="{{ '/troubleshooting.html#report-a-problem' | relative_url }}">Report a problem</a></li>
    </ul>
  </div>
</div>

<div class="guide-lists">
{%- for group in site.data.guides %}
  <section>
    <h2>{{ group.title }}</h2>
    <ul>
    {%- for item in group.items %}
      <li><a href="{{ item.url | relative_url }}">{{ item.label }}</a><span>{{ item.text }}</span></li>
    {%- endfor %}
    {%- if forloop.last %}
      <li><a href="https://github.com/{{ site.repository }}/blob/main/CONTRIBUTING.md">Contributing</a><span>Project rules, and how to send a change</span></li>
      <li><a href="https://github.com/{{ site.repository }}/blob/main/CHANGELOG.md">Changelog</a><span>What each version brought</span></li>
    {%- endif %}
    </ul>
  </section>
{%- endfor %}
</div>
