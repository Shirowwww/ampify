---
title: "API: services"
description: Web requests, notifications, shortcuts, clipboard, colors, Discord, Spotify, MIDI, local remote, files, AirPlay and more.
---

# API: services

Everything around the music. *Preview*, except `http.get` and `uri`.

```js
Ampify.notify({ title: "Ampify", text: "Ready" });   // permission notifications
```

## Notifications, shortcuts, clipboard

```js
Ampify.notify({ title, text })
Ampify.keyboard.bind("Ctrl+Alt+L", fn)       // permission ui.keyboard
Ampify.keyboard.unbind("Ctrl+Alt+L")         // false if you had not bound it
Ampify.keyboard.normalize("ctrl+alt+l")      // "Ctrl+Alt+L", or null; no permission (since 2.0.0)
Ampify.clipboard.copy(text)                  // clipboard.write; boolean, 1 MB at most
Ampify.clipboard.paste()                     // clipboard.read; string, or null without text
```

## Web requests

Permission `network:<host>`. https only, to declared hosts. A redirect is followed on the same host only.

```js
Ampify.http.get(url, { headers })            // Promise: { status, text }
Ampify.http.post(url, body, { headers })
Ampify.http.put(url, body, { headers })
Ampify.http.patch(url, body, { headers })
Ampify.http.del(url, { headers })
Ampify.http.postForm(url, fields)            // multipart/form-data
Ampify.http.gifFromVideo(url, { side, fps, seconds })  // Promise: { type, base64 }
Ampify.http.webpFromVideo(url, { side, fps, seconds, quality })  // Promise: { type, base64 }
Ampify.http.open(url)                        // opens a page; Apple Music links open in Apple Music
```

- A string body is sent as a form, an object as JSON.
- Headers allowed: `content-type`, `authorization`, `accept`, `origin`.
- 64 KB per body (8 MB for `postForm`), 8 MB per reply (cut there), 4 requests at once. Errors give status 0.
- `postForm` fields are texts or `{ filename, type, base64 }`.
- `open` answers `false` within 10 seconds of your previous page.
- Since 2.1.0, `get` and `post` take `{ binary: true }`: `text` then holds one character per byte, 0 to 255.
- A redirect to another host gives status 0 and its address in `location`, for an element that declares that host too.

`gifFromVideo` turns an MP4 (8 MB at most) into a looping GIF: `side` 200 px (480 max), `fps` 10 (25 max), `seconds` 30
max. It needs H.264 (on Windows N, the Media Feature Pack) and rejects with the reason, also when the image is over 3 MB.

`webpFromVideo` does the same as an animated WebP, lighter and in full colour: `side` 200 px (480 max), `fps` the video's
own (30 max), `seconds` 60 max, `quality` 85 (0 to 100; under about 75, blocks stay behind in still areas). It came after
1.9.7: check `typeof Ampify.http.webpFromVideo` and fall back to the GIF on an older Ampify.

## Links, icons, crypto

```js
Ampify.uri.parse(text)           // https, music:, itms:, itmss: links of music.apple.com
Ampify.uri.build(...)
Ampify.uri.isSong(link)          // a link, or what parse gave
Ampify.uri.isAlbum(link)
Ampify.uri.isPlaylist(link)
Ampify.uri.isArtist(link)
Ampify.uri.isStation(link)
Ampify.icons.get(name)           // SVG string
Ampify.icons.names()              // play, pause, next, heart, timer... and music (since 2.0)
Ampify.crypto.md5(text)          // hexadecimal
```

An album link naming a song (`?i=`) counts as a song, not an album.

## Colors

```js
Ampify.color.extract(pixels, width, height)  // RGBA pixels
Ampify.color.fromArtwork(url)                // Promise; https://*.mzstatic.com only
Ampify.color.playing()                       // Promise: colors or null; player.read
```

All give `PROMINENT`, `VIBRANT`, `DARK_VIBRANT`, `LIGHT_VIBRANT`, `DESATURATED`, `VIBRANT_NON_ALARMING` and `palette`.

## Fonts

```js
Ampify.fonts.roles()             // { [role]: { family, weight, size, fromTheme } }
Ampify.fonts.style(name)         // { role, family, weight, size, fromTheme } or null
```

These are the theme's [font roles](../themes/properties.md#fonts).

## Discord

Permission `ipc.discord`, setting `discord.enabled`. While a service on this page is off, its calls return `false` and
log a line.

```js
Ampify.discord.setActivity({ clientId, type, statusDisplay, details, state, largeImage, largeText,
  smallImage, smallText, detailsUrl, stateUrl, largeUrl, smallUrl, buttons: [{ label, url }], startMs, endMs })
Ampify.discord.clear()
```

`clientId` is a Discord application id. `type` is `playing`, `listening`, `watching` or `competing`; `statusDisplay` is
`name`, `state` or `details`. Links are https, two buttons at most. One update every 4 seconds; the last element wins.

## Tray

Permission `ui.tray`, setting `tray.enabled`.

```js
Ampify.tray.setMenu([{ label, onClick, checked, enabled }, "-"])  // "-" is a separator; 20 at most
Ampify.tray.onClick(fn)
```

## MIDI

Permission `midi.input`, setting `midi.enabled`, engine process.

```js
Ampify.midi.on("note:60", fn)    // also "cc:7", "ch2:note:36", "note:*", "*"; fn({ type, channel, number, value })
Ampify.midi.devices()            // names
```

`midi.device` picks the device. `midi.map` links keys to commands without any element:
`note:60=next;note:62=previous;cc:20=play;cc:7=gain`.

## Local remote

Setting `remote.enabled`, engine process, no permission. It listens on `127.0.0.1` only, port `remote.port` (8974).

```js
Ampify.remote.setState(object)   // shown in GET /status under extensions.<id>; 4 KB at most
```

Send the token (`ampify config remote.token`) in `X-Ampify-Token`. Requests from web pages are refused.

```sh
curl -H "X-Ampify-Token: <token>" http://127.0.0.1:8974/status
```

| Request | Effect |
|---|---|
| `GET /status` | `{ playing, positionMs, durationMs, track, gainDb, extensions }` |
| `POST /play`, `/pause`, `/next`, `/previous` | Player command; `409` if not possible now |
| `POST /volume?db=-6` | A gain, capped by `audio.maxGainDb` |

## Spotify

Permission `spotify.control` (since 2.1.0). It asks the Spotify app of this PC, which has to be open: Ampify never starts
it, reads no password and sends nothing by itself.

```js
await Ampify.spotify.state()           // { running, signedIn, premium, elsewhere }
await Ampify.spotify.current()         // { uri, playing }, or null
await Ampify.spotify.search("HUMBLE. Kendrick Lamar")
// [{ uri, title, artists, album, durationMs, explicit }], ten at most, or null
await Ampify.spotify.play(uri)         // also pause(), resume(), seek(ms): true once done
await Ampify.spotify.mute(true)        // in the volume mixer of Windows; false gives the sound back
```

- `elsewhere` is `true` while another device of the account plays.
- `null` or `false` means that Spotify did not answer.
- `mute` waits until Spotify has a sound in the mixer: call it before `play`, without waiting for it.
- A Spotify that an element muted is paused and heard again when the element stops and when Apple Music closes.
- Spotify forbids plays started by a program to raise a count, and may close an account for it. Say so before you
  start, and leave Spotify alone once the user takes it in hand.

## Files

Permission `fs.open` (since 2.1.0). Windows shows its **Open** window, and you get the text of the file the user picks.

```js
const file = await Ampify.fs.openText({ types: ["csv", "json"] })   // { name, text }, or null when nothing is picked
```

16 MB at most, ten types at most. UTF-8, UTF-16 and Windows' Western text are read. You never see the path, and cannot open
the file again without asking.

Permission `fs.output`. For other programs, such as an OBS text source.

```js
Ampify.fs.writeText("now-playing.txt", text)   // goes to output\<id>\
```

`.txt`, `.json`, `.csv`, `.html` or `.xml`; 16 files of 256 KB at most. You cannot read or delete them.

## Pictures

An image to share, drawn from a description in pixels (since 2.0).

```js
const picture = await Ampify.picture.draw({
  width: 1080, height: 1080, background: "linear-gradient(#5B2A86, #1B1B2F)",
  items: [
    { image: artwork, x: 90, y: 90, width: 420, height: 420, cornerRadius: 24 },
    { text: "My week", x: 90, y: 560, width: 900, size: 96, weight: 800 },
  ],
});
picture.src            // for an image node
picture.copy()         // permission clipboard.write
picture.save("week.png")  // permission fs.output: in output\<id>\, shown in Explorer
```

An item is a `box` (a colour or a gradient), an `image` (an artwork address of Apple Music, or a cover `Ampify.library.artwork` gave) or a `text` (`size`, `weight`,
`spacing`, `color`, `align`, `maxLines`), the last one on top. 64 items, 2160 pixels a side. The promise rejects with the
reason when the description cannot be drawn.

## AirPlay

Permission `airplay.control`, no setting. A remote for a HomePod or Apple TV on your network: what it plays, transport
and volume. It does not send your queue or sound. Not yet tried on a real device. Example:
[`airplay-remote`](../../extensions/airplay-remote/).

```js
Ampify.airplay.scan()          // starts looking: [{ id, name, kind, model, canControl, needsPin, paired }]
Ampify.airplay.pair(id)        // Apple TV shows a PIN; true when started
Ampify.airplay.pair(id, pin)   // finishes; the TV is remembered
Ampify.airplay.connect(id)     // boolean; a HomePod at once, an Apple TV once paired
Ampify.airplay.disconnect()
Ampify.airplay.nowPlaying()    // { title, artist, album, state, positionMs, durationMs, volume } or null
Ampify.airplay.play()          // false until connected, as the next four
Ampify.airplay.pause()
Ampify.airplay.playPause()
Ampify.airplay.next()
Ampify.airplay.previous()
Ampify.airplay.setVolume(percent)   // 0 to 100
Ampify.airplay.on(event, fn)        // returns the unsubscribe
```

| Event | `fn` gets |
|---|---|
| `devices` | `{ devices }` |
| `pairing` | `{ device, step }`: `pin`, `done` or `failed` (with `error`) |
| `connection` | `{ device, state }`: `connected` or `failed` (with `error`) |
| `nowPlaying` | `{ device, nowPlaying }` |

`kind` is `homepod`, `appletv` or `other`. `state` is `playing`, `paused`, `stopped`, `loading`, `seeking` or `idle`;
`volume` is `null` until known. Apple TV needs tvOS 13 or later; keys are kept in `airplay-pairings.json`. Discovery
needs Windows 10 1903 or later. One connection per element.

## App and extension link

An app and an extension with the same id can exchange JSON messages.

```js
Ampify.link.post(message)     // true if the other one runs; 64 KB at most
Ampify.link.on(fn)            // fn(message); returns the unsubscribe
Ampify.link.connected()
```

Messages arrive in order, later. They are lost if the other side is not running, so let the second to start say hello.
Both share one storage file: let only one write it.
