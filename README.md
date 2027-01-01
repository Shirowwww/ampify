<div align="center">

<img src="docs/assets/logo.svg" width="96" alt="">

# Ampify

**Themes, extensions and a Marketplace for Apple Music on Windows.**

What Spicetify does for Spotify, for the official Apple Music app. You keep lossless, Dolby Atmos, your library
and its sync.

[![Latest release](https://img.shields.io/github/v/release/Shirowwww/ampify?display_name=tag&sort=semver&style=flat-square&color=fa233b)](https://github.com/Shirowwww/ampify/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Shirowwww/ampify/total?style=flat-square&color=2ea043)](https://github.com/Shirowwww/ampify/releases)
![Windows 10 | 11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6?logo=windows&style=flat-square)
[![License](https://img.shields.io/badge/license-PolyForm%20Noncommercial-blue?style=flat-square)](LICENSE)

### [Download](https://github.com/Shirowwww/ampify/releases/latest) &nbsp;·&nbsp; [Website](https://shirowwww.github.io/ampify/) &nbsp;·&nbsp; [Themes](https://shirowwww.github.io/ampify/themes.html) &nbsp;·&nbsp; [Extensions](https://shirowwww.github.io/ampify/extensions.html) &nbsp;·&nbsp; [Docs](https://shirowwww.github.io/ampify/documentation.html)

<a href="https://shirowwww.github.io/ampify/#film"><img src="docs/assets/readme/film.webp" width="100%" alt="Watch the video: Ampify in 55 seconds"></a>

</div>

## Install

You need Windows 10 or 11 (x64) and Apple Music from the Microsoft Store. Close Apple Music, then paste this in
PowerShell. No administrator rights needed:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Open Apple Music as usual, click **Ampify** at the bottom of the sidebar, and install a theme. It is on at once.

<details>
<summary>Prefer a download, or want to read the script first?</summary>

**Download:** get `ampify-<version>-windows-x64.zip` from the
[latest release](https://github.com/Shirowwww/ampify/releases/latest), extract the whole zip, and double-click
`ampify_setup.exe` in the new folder. It will not run from inside the zip.

**Read the script:**

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 -OutFile install.ps1
notepad install.ps1
powershell -ExecutionPolicy Bypass -File install.ps1
```

</details>

> [!WARNING]
> Windows Defender or SmartScreen may warn about a file: the programs are not code-signed yet, and Ampify loads its DLL
> into Apple Music, which some malware also does. For SmartScreen, choose "More info", then "Run anyway". If Defender
> names a threat, [check the file first](docs/troubleshooting.md#windows-or-an-antivirus-blocks-ampify). Never switch
> protection off.

## What you can do with it

<table>
<tr>
<td width="50%" valign="top"><img src="docs/assets/readme/themes.webp" alt="The same album page going through eight themes"><br>
<b>Change the whole look.</b> Nine themes and 21 colour schemes: Apple's Liquid Glass, Apple Music as on a Mac, a
Windows 11 app, Catppuccin, Nord... Spicetify <code>color.ini</code> palettes work too.</td>
<td width="50%" valign="top"><img src="docs/assets/readme/fullscreen.webp" alt="The full-screen player: a fluid in the colours of the cover flows behind it"><br>
<b>Bring full screen to life.</b> A fluid in the colours of the album flows with the music, and the cover pulses on the
beat. Or go the other way: a pure black background with only the artwork.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/assets/readme/look.webp" alt="The pointer going over the themes in the settings, a small Apple Music beside them taking on each one"><br>
<b>See it before you pick it.</b> In <b>Settings > Ampify > Look</b>, a small Apple Music takes on each theme, bar and
accent colour as you point at it. Undo takes a choice back.</td>
<td width="50%" valign="top"><img src="examples/listening-stats/preview.jpg" alt="The Listening stats page: 276 hours in large, then a wall of album artwork"><br>
<b>Listening stats.</b> Your hours, the artwork of what you play most, your days as charts, and a picture of your year to
share.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="extensions/automix/preview.jpg" alt="Two songs overlapping as one fades into the other"><br>
<b>AutoMix.</b> Each song blends into the next in time with the beat, as Apple's own AutoMix does on a Mac.</td>
<td width="50%" valign="top"><img src="extensions/sing/preview.jpg" alt="A microphone and a slider that lowers the voice"><br>
<b>Sing.</b> Turn the singer's voice down, or all the way off, and take over. A Studio quality uses your graphics card.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/assets/readme/song-panel.webp" alt="The Song panel opening beside an album, then scrolling from the cover to the lyrics and the queue"><br>
<b>Song panel.</b> Lyrics lit word by word, tempo, key, credits and what comes next, beside the page you are on.</td>
<td width="50%" valign="top"><img src="examples/discord-presence/preview.jpg" alt="Discord showing the song playing in Apple Music"><br>
<b>Discord.</b> Your status shows the song, its cover and its progress, with a button that opens it in Apple Music.</td>
</tr>
</table>

There is more, most of it in the Marketplace inside Apple Music:

- **Listening:** playback speed from half to double, a queue sorted so that songs flow, a sleep timer, shortcuts to skip
  tracks from any program, an equalizer that moves in the playback bar.
- **Your rules:** never hear a song, an album or an artist again, and get the explicit or the clean version when Apple has
  both.
- **Your music:** a history of what played on this PC, new releases from the artists you listen to, Last.fm scrobbling.
- **Fixes for Apple Music:** songs stuck at 0:00, sound that cuts out in Lossless, blurry lyrics, a library that will
  not open after a crash.

In **Settings > Ampify**, put the sidebar and the playback bar's buttons in your own order, choose Dolby Atmos or stereo
for each audio output, and more.

Ampify speaks English, French, German, Spanish, Portuguese, Russian, Japanese, Simplified Chinese, Italian and Korean.

## Good to know

**Does it modify Apple Music?** Not its programs. Ampify loads next to the app when it starts, so uninstalling it gives
you the original back. To drop only the theme, click **Use Apple Music's look** in the Marketplace.

**What happens when Apple updates the app?** Ampify keeps working when the new version's player still matches what it
knows. When it does not, or after two failed starts, Ampify turns itself off and Apple Music opens as usual until an
Ampify update fixes it.

**How does Ampify update?** By itself, once a day, while Apple Music is closed, after checking the file's SHA-256. Settings can make
it ask first, or never look.

**Are extensions safe?** One that needs a permission shows it before you accept, and asks again if an update needs more.

**Does it collect anything?** No account, no analytics. [Privacy](docs/privacy.md) lists what stays on your PC and which servers
Ampify contacts.

**Something looks wrong?** Run `ampify doctor`, or read [Troubleshooting](docs/troubleshooting.md). If it is still
there, open an [issue](https://github.com/Shirowwww/ampify/issues) with the zip that `ampify report` makes. It masks your
name, folders and what you played; have a look through it before you post it.

How does it compare? [Ampify, Spicetify or Cider](https://shirowwww.github.io/ampify/guide.html).

## Make your own

A theme is CSS with stable names such as `.sidebar`, `.playbar` or `.card`. An extension is one JavaScript file
(TypeScript and JSX work too, with esbuild). Three commands take you from nothing to the
Marketplace (the last one needs the GitHub CLI):

```
ampify new theme my-theme      # a starter that runs (or extension, snippet, app)
ampify dev my-theme            # Apple Music reloads it each time you save
ampify publish my-theme        # checks it, then opens a pull request
```

Start with [Create](https://shirowwww.github.io/ampify/create.html), your
[first theme](https://shirowwww.github.io/ampify/themes/guide.html) or your
[first extension](https://shirowwww.github.io/ampify/extensions/guide.html). The
[theme format](https://shirowwww.github.io/ampify/themes/format.html), the
[API](https://shirowwww.github.io/ampify/extensions/api.html) and the
[command line](https://shirowwww.github.io/ampify/cli.html) each have a page.

## Help out

Bug reports and pull requests are welcome: [Contributing](CONTRIBUTING.md) says how, and
[Building](https://shirowwww.github.io/ampify/development/building.html) how to compile Ampify with Visual Studio. What
changed in each version is in the [changelog](CHANGELOG.md).

Ampify is free and stays free. If it makes your music nicer, you can buy me a coffee:

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/shirowww)

## License and credits

[PolyForm Noncommercial 1.0.0](LICENSE): use, read and change Ampify for anything but commercial use, and keep the credit
line at the top of that file. What you make for Ampify with its documented formats and API is yours, under the license you
pick. The [examples](examples) and the starters made by `ampify new` are under the [MIT license](examples/LICENSE).

Ampify builds on QuickJS-ng and on what AMExclusive learned about Apple Music's player; [CREDITS.md](CREDITS.md) has the
full list. Apple Music is a trademark of Apple Inc. Ampify is not affiliated with Apple.
