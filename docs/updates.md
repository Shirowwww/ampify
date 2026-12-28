---
title: Update, turn off, uninstall
description: How Ampify updates itself, how to turn it off for a while, and how to uninstall it and get Apple Music's own look back.
---

# Update, turn off, uninstall

Ampify updates itself, and each step back to the original Apple Music takes one click or one command.

## Updates

Once a day, after Apple Music closes or when you sign in to Windows, Ampify looks for a new release, checks it and
installs it. The next start of Apple Music uses it and shows what changed. If Apple Music stays open in the
notification area, the update waits.

**Settings > Ampify > Advanced > Ampify updates** changes that:

| Choice | What happens |
|---|---|
| Install them on their own | Installed while Apple Music is closed |
| Ask me first | A notification offers the version; a click installs it. Ignored, it comes back a week later |
| Never | Ampify does not look for updates |

Themes, snippets and extensions follow the Marketplace by themselves. Only one that asks for a new permission waits
for you: its card shows **Update**.

To update now, close Apple Music and run:

```
ampify update --apply
```

Your settings stay, whichever way you update.

## Turn Ampify off

| To | Do this |
|---|---|
| Drop the theme only | **Turn off** on the theme in the Marketplace, or **Use Apple Music's look** at the end of the list |
| Turn all of Ampify off | `ampify restore` in a terminal |
| Turn it back on | `ampify apply` |

An Apple Music that is already open keeps Ampify until you close it. Your themes and settings stay.

## Uninstall

Open Windows **Settings > Apps > Installed apps**, find **Ampify for Apple Music**, then **Uninstall**. Or run
`ampify uninstall`: it opens the same window.

It removes the program and its start with Windows. A box, unticked, offers to delete your themes and settings too.
Apple Music then works as before.

`ampify uninstall --yes` does it without a window and keeps your files; add `--delete-data` to delete them.

## What the installer adds

| What | Where |
|---|---|
| The program | `%LOCALAPPDATA%\Programs\Ampify` |
| Your themes and settings | `%USERPROFILE%\Ampify` |
| A start-up entry | Task Manager > Startup apps. It asks Windows to load Ampify with Apple Music, checks for an update, then ends |
| The `ampify` command | Your Path, for any new terminal |

Nothing of Ampify stays in the background, unless Windows refuses to load it with Apple Music: the launcher then waits
for Apple Music instead.
