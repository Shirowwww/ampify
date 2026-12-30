---
title: Troubleshooting
description: Ampify is off, Windows or an antivirus blocks it, a song does not start in Apple Music, or the library does not open. What to do.
---

# Troubleshooting

Start with `ampify doctor` in a terminal: it checks everything and says what is wrong.

## Ampify is off

Apple Music opens with its own look, and a notification said that Ampify is off. Two causes:

| Notification | Why | What to do |
|---|---|---|
| "Ampify skipped this start" | Apple Music closed by itself at start twice in a row. Ampify sat out one start, in case it was the cause | Close Apple Music and open it again: Ampify is back |
| "Ampify can't load on this version" | Apple Music updated itself and its player changed | Nothing. The next Ampify update brings it back by itself |

No notification? Run `ampify apply`, then restart Apple Music. If a theme or an extension makes Apple Music close,
turn off the last one you added.

**Only the theme is missing?** Look at **Settings > Accessibility > Contrast themes** in Windows. While a contrast theme
is on, Ampify leaves its colors to Windows so that everything stays readable. Your theme and snippets come back when you
turn it off.

## Windows or an antivirus blocks Ampify

Ampify is not code-signed yet, and it loads a library into Apple Music. Some malware does that too, so a scanner can
take Ampify for one.

| Message | What to do |
|---|---|
| "Windows protected your PC" | Click **More info**, then **Run anyway** |
| "An Application Control policy has blocked this file" | Smart App Control, or your work or school, refuses unsigned programs. See below |
| A threat name, such as `Wacatac` | Do not allow it yet. Check the file as below, then [open an issue](https://github.com/Shirowwww/ampify/issues) with the threat name and your Ampify version |

**Check a file.** Download Ampify only from its
[releases](https://github.com/Shirowwww/ampify/releases/latest). Each one has a `SHA256SUMS.txt`: the zip you have is
the published one when this prints the same code.

```powershell
Get-FileHash ampify-*-windows-x64.zip
```

**Smart App Control** is in Windows Security > App & browser control. While it is on, Windows will not run Ampify.

> [!WARNING]
> On some versions of Windows, Smart App Control cannot be turned back on without a reset. Read Microsoft's note there
> before you decide.

## Apple Music does not open at all

Windows starts Ampify's launcher with Apple Music, so if an antivirus removed the launcher, neither starts. Install
Ampify again, or run `ampify restore` to open Apple Music without it.

## A song does not play

| What you see | What to try |
|---|---|
| Stuck at 0:00 | Keep **Settings > Ampify > Advanced > Network** on IPv4 first, the default |
| The first song goes silent after about 15 seconds, then comes back | [Start a new licence file](#the-first-song-goes-silent-for-a-few-seconds) |
| Stops around 15 seconds with Lossless on | Keep the **Playback guard** extension on, the default |
| Pages and songs slow to load | Run `ampify doctor`. If it reports long proxy detections and you need no proxy, run `ampify config apple.proxy no-autodetect` |

## The first song goes silent for a few seconds

Apple Music does this without Ampify too, when the file with the licences of the songs you played has grown large: at
25 MB it takes longer to read than the first part of the song lasts.

Past 10 MB, Ampify renames that file before Apple Music opens, and Apple Music makes a new, small one. It leaves the file
alone if you have songs downloaded for offline use, if your Music folder is not on a drive of this PC, or if the PC is
offline. The setting is in **Settings > Ampify > Advanced** (`apple.licenceFile`), and `logs\attach.log` says what was
done.

Ampify looks for downloaded songs in the Music folder of Windows only. If you moved Apple Music's media folder somewhere
else and you download songs, turn this setting off, so that the file is never renamed.

To do it yourself, close Apple Music, open this folder in File Explorer, and add `.old` to the name of the file that ends
in `.msprhw.hds`:

```
%LOCALAPPDATA%\Packages\AppleInc.AppleMusicWin_nzyj5cx40ttqa\LocalState\Apple\CS\AppleMusic
```

Rename the old file rather than delete it, so you can put it back. Downloaded songs still played in our tests, even
offline, but if one does not, download it again.

## The library does not open (error 9039)

A part of Apple Music kept running after a crash. Close Apple Music, wait ten seconds, open it again. If it comes
back, end `AMPLibraryAgent.exe` in the Task Manager while Apple Music is closed.

## Apple Music crashes

`ampify doctor` names the programs known to crash it: 3Dconnexion's driver, and RivaTuner, which draws MSI
Afterburner's display. It also gives the fix for each.

## Report a problem

1. Click **Export a report** in **Settings > Ampify > Advanced**, or run `ampify report`.
2. Look through the zip, in `%USERPROFILE%\Ampify\reports`. Your name, e-mail addresses and what you played are
   masked, and nothing is sent by itself.
3. Attach it to an [issue](https://github.com/Shirowwww/ampify/issues), with what you did and what you saw.
