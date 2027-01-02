---
title: "API: player"
description: Read the song playing, control playback, work with the queue and lyrics, and get analysis and library data.
---

# API: player

The song playing and the user's music. Reading needs `player.read`, commands need `player.control`.

```js
Ampify.player.on("trackchange", ({ track }) => {
  if (track) Ampify.log(track.artist + " - " + track.title);
});
```

## State and events

```js
Ampify.player.state()           // see below
Ampify.player.on(event, fn)     // fn(state)
Ampify.player.off(event, fn)
Ampify.player.progress()        // 0 to 1; 0 while the length is unknown
Ampify.player.formatTime(ms)    // "3:07", "1:02:05"
```

| Event | Fires when |
|---|---|
| `trackchange` (`songchange`) | The song changes |
| `statechange` (`onplaypause`) | Play or pause, the length becomes known, or the position jumps |
| `progress` (`onprogress`) | The position reaches another whole second |
| `lyricschange` | Lyrics arrive |

`state()` returns `{ playing, positionMs, durationMs, track, source, interfaceStalledMs }`. `source` is `"apple"`
(Apple's player), `"smtc"` (Windows' media controls) or `""`. `interfaceStalledMs` is how long Apple Music's window has
not answered: 0 when it answers, in the engine, or with `apple.watchdog` off.

`track` is `null` or:

| Field | Value |
|---|---|
| `id` | `t-` and 16 characters, made from title, artist and album |
| `title`, `artist`, `album` | Text |
| `queueItemId` | Apple's queue entry: a song queued twice has two |
| `catalogId` | Apple's catalog id, `""` for a song outside it |
| `variantId` | `lossless`, `hi-res-lossless`, `dolby-atmos`, `spatial`, `surround`, `other` or `""` |
| `atmos`, `lossless` | Booleans |
| `sampleRate`, `bitDepth` | Hz and bits (since 1.5.9), `0` when unknown |
| `contentRating` | `explicit`, `clean` or `""` (since 1.6) |
| `artwork` | An https cover address, often `""` |
| `artworkColor` | `#RRGGBB` or `""` |

The sample rate and bit depth arrive a few seconds into a song, with a `progress` event. Apple often leaves the bit depth
out: Ampify then reads it from the stream of a lossless song (since 2.1.0). It stays `0` for a song without a `catalogId`,
and while nothing in Ampify follows the sound. `smtc` gives neither.

On Apple Music 1.1792, Ampify counts the position itself and corrects it from the lyrics pane. With that pane closed, a
jump or a slow start may show late.

## Commands

```js
Ampify.player.play()               // true when the app accepted
Ampify.player.pause()
Ampify.player.toggle()
Ampify.player.next()
Ampify.player.previous()
Ampify.player.seek(ms)
Ampify.player.skipForward(ms)      // 15 s by default; false without a song
Ampify.player.skipBack(ms)
```

The setting `player.appleCommands = 1` makes play, pause, next and previous go to Apple's player first.

## Shuffle and repeat

*Preview.* Interface process only.

```js
Ampify.player.shuffle()            // true, false or null
Ampify.player.repeat()             // "off", "all", "one" or null
Ampify.player.setShuffle(on)       // true once the player is in that state
Ampify.player.setRepeat(mode)      // "off", "all", "one"
Ampify.player.toggleShuffle()
Ampify.player.toggleRepeat()       // off, all, one, off...
```

These press Apple's own buttons. In the engine, or when the window lacks them, readers give `null` and setters `false`.
A setter waits up to 4 seconds; the first repeat change after launch can take 3.

## Volume

```js
Ampify.player.setVolume(volume)      // 0 to 1, preview
Ampify.player.muted()                // true, false or null, preview
Ampify.player.setMute(on)            // needs player.control
Ampify.player.toggleMute()           // needs player.control
Ampify.player.increaseVolume(step)   // share of Apple's slider, 0.1 by default, 1 at most
Ampify.player.decreaseVolume(step)
```

- `setVolume` answers `false` until a song has started; the log says why it failed.
- From the interface it moves Apple's slider. From the engine the sound changes but the slider does not.
- The slider is in decibels (30 dB range): a volume of 0.5 shows at about 80%.
- Mute and steps follow the slider's position. `setMute(false)` restores the level you muted from, else half.
- Until the volume is known they answer `null` or `false`. See [`audio.volume()`](api-audio.md#levels).

## Speed

```js
Ampify.player.setRate(rate, { preservesPitch })  // 0.5 to 2 (since 1.6)
Ampify.player.rate()                             // 1 until one is set
Ampify.player.preservesPitch()                   // true by default (since 1.7.1)
```

The speed stays across pauses, seeks and songs until `setRate(1)`. It works from both processes, and the readers catch up
a moment later. Lyrics and position follow it. `preservesPitch: false` lets the pitch follow the speed; left out, your
last choice stays.

- Sound follows the speed since 1.7.1.
- A song in Dolby Atmos keeps normal speed. Apple Music moves to stereo versions with the next stereo song, or the next
  album or playlist you play.

## Queue

```js
Ampify.player.queue.list()
// { available, complete, source, reason,
//   items: [{ id, title, artist, album, durationMs, section, catalogId, libraryId, artwork }] }
Ampify.player.queue.remove(itemId)                   // preview, entries still to come
Ampify.player.queue.move(itemId, beforeItemId)       // preview (since 1.6)
Ampify.player.queue.add(catalogId, { position })     // a catalog song, "next" or "last" (since 1.8.8)
Ampify.player.queue.add(libraryId, { position, library: true })  // a song of the library (since 2.0)
```

- `section` is `history`, `current`, `next-added`, `next` or `autoplay`. 500 entries at most.
- Before Apple Music 1.1795, only the current song shows until the Up Next panel has been opened once, with
  `complete: false` and a `reason`.
- `move` needs two entries still to come and waits up to 3 s for Apple. To reorder all, move each before the last.
- `add` answers `true` once Apple has taken the song. It needs Apple Music 1.1795, and an extension running in its window.
- `catalogId` is `""` for a file of the user's own. `libraryId` then names it: its `persistentId` in the library, `""` for a
  song that is not there (since 2.0).
- `list()` may show the old order for a moment after a move: work with ids, not positions.

`artwork` goes straight into an [`image` node](api-interface.md#nodes): an https address, `"artwork:<id>"` or `""`.

## Lyrics

```js
Ampify.player.lyrics()             // null, or the object below
Ampify.lyrics.current()            // the same, as a Promise
// { source: "apple", synced, language, text,
//   lines: [{ start, end, text, words: [{ start, end, text }] }] }
```

These are Apple Music's own lyrics. They load when its lyrics pane opens, then `lyricschange` fires. Times are in
milliseconds; `start`, `end` and `words` come with synced lyrics, `words` only when Apple times them.

## Artwork

```js
Ampify.player.artwork()            // Promise: null or { type, base64 }, preview
```

`type` is `image/jpeg` or `image/png`. It is the cover Windows shows, which may lag a second or two after `trackchange`.
For its colors, see [Colors](api-services.md#colors).

## Music analysis

```js
Ampify.music.analysis(catalogIds, { storefront })  // Promise: { [id]: analysis } (since 1.6)
Ampify.music.mood(analysis, part)                  // "happy", "calm", "sad", "tense" or null
```

Apple's own analysis of catalog songs, one id or a list of up to 250. No account or network permission is needed. The
storefront is `Ampify.storefront`, then the US one.

| Field | Content |
|---|---|
| `bpm` | `beginning`, `main`, `ending`, `percentDeviation` |
| `key` | `{ tonic: "A", mode: "major" }` per part |
| `loudness` | `{ value, peak, range }` in dB, per part |
| `energy`, `valence`, `danceability`, `acousticness`, `melodicness` | 0 to 1, per part |
| `beats` | `beatsInMilliseconds`, `barsInMilliseconds` |
| `vocalActivity` | `[{ startInMilliseconds, endInMilliseconds, strength }]`, `very-low` to `very-high` |
| `mood` | Read by Ampify from valence and energy |

A song without analysis is absent from the answer. The promise rejects when Apple cannot be reached.

## A page and an artwork by name

```js
await Ampify.music.find({ kind: "artist", name: "Billie Eilish" })   // or "album", "song" with { name, artist } (since 2.0)
// { id, name, artist, url, artwork, color }, or null
```

For names that come without an ID, such as those of a play history. `url` opens the page with `Ampify.ui.goTo`, `artwork`
goes in an `image`, `color` is the artwork's own. `{ size }` sets the artwork's side in pixels, 600 by default. `null`
when Apple has nothing by that name; the promise rejects when Apple cannot be reached.

## Songs of the catalog

```js
await Ampify.music.songs({ isrc: ["USUM71703085"] })   // or { ids }, { upc } (since 2.1.0)
await Ampify.music.search("HUMBLE. Kendrick Lamar")     // best first (since 2.1.0)
// [{ id, isrc, title, artist, album, durationMs, rating, date, playable, artwork, url,
//    albumArtist, albumDate, compilation, single, upc }]
```

- One `songs` request takes 25 `isrc`, 100 `ids` or 25 `upc` (every song of these albums). What Apple does not know is
  missing, and one `isrc` may bring several songs.
- `rating` is `"explicit"`, `"clean"` or `""`. `playable` is `false` for a song the store no longer plays.
- Every element shares Apple's limit on searches, so look songs up by code when you can: sixty searches may go at once,
  then one every two seconds. A search waits its turn; when
  Apple takes none for a while, the promise rejects with an error whose `waitMs` says how long.
- `{ size }` and `{ storefront }` as above.

## The other version

```js
await Ampify.music.twin(track.catalogId, "explicit")   // or "clean" (since 1.8.8)
// { id, title, artist, album, rating }, or null
```

The same song in Apple's explicit or clean version: from the same album first, else by its title and artist. `null` when
Apple has no other version, and for a song that is in the wanted one already. `{ storefront }` as above.

## The beat

```js
Ampify.music.beat()                      // the beat now and the next ones (since 1.8.8)
Ampify.music.beat({ source: "sound" })   // from the bass alone; "song": from Apple's analysis alone
```

| Field | Content |
|---|---|
| `source` | `"song"`: Apple's analysis and the playback position; `"sound"`: the bass heard; `"none"` |
| `playing` | `true` while the song moves on |
| `positionMs` | Where the song is |
| `bpm` | The tempo there, `null` when unknown |
| `phase` | 0 on the beat, towards 1 at the next |
| `barPhase`, `beat` | The same over the bar, and the beat's number in it from 1; `null` without bars |
| `confidence` | 0 to 1 |
| `beats` | `[{ at, bar }]`: the last beat and those of the next 4 seconds. `at` is in ms from now, `bar` is `true` on the first beat of a bar. Empty in pause |

- It answers at once. The first call for a song asks Apple for its analysis, so `"song"` comes a moment later.
- After a seek, the next call is right. No need to call it more than once or twice a second: `beats` says what comes.
- With `audio.analyze` as well, the bass tells how late the song is heard, and `confidence` goes from 0.9 to 1. It also
  takes over, at 0.6 at most, in a song without analysis and during an AutoMix mix.
- `{ source }` gives one reading alone, or `"none"` where there is none. Ask for both to compare them or blend them:
  their `at` count from the same now, when each beat is heard. `"sound"` needs `audio.analyze`. It listens
  while you ask at least once a second, and answers once it has heard a few beats.
- It runs in the interface process. In the audio process, `source` is `"none"`.

## Library

*Preview*, permission `library.read`; `player.read` is enough for `artwork`.

```js
Ampify.library.tracks()            // Promise: track[]
// { persistentId, catalogId, title, artist, album, albumArtist, genre, composer, year, trackNumber, discNumber,
//   albumId, playCount, skipCount, lastPlayed, dateAdded, durationMs }
Ampify.library.artwork(persistentId)  // Promise: an image node's src, or "" (since 2.0)
```

It reads Apple Music's library file, so counts update a little after a play. Ids are 16 hexadecimal digits, dates are
Unix times in ms. Unknown texts are `""`, unknown numbers 0. An unreadable file rejects the promise.

`artwork` is the cover Apple Music keeps on the PC, the user's own files included. It is the path of a file, which an
[`image` node](api-interface.md#nodes) and [`picture.draw`](api-services.md) take; it cannot be read otherwise.

## Playlists

*Preview*, since 2.1.0. Permission `library.read` to read and open them, `library.write` to make and change them.

```js
await Ampify.playlists.list()              // [{ id, name, count, mine }]
await Ampify.playlists.tracks(id)          // [{ entry, persistentId, catalogId, title, artist, album, durationMs }], or null
Ampify.playlists.open(id)                  // its page in Apple Music

const id = await Ampify.playlists.create({ name, description, cover })
await Ampify.playlists.add(id, catalogIds, { before: entry })   // at the end without before
await Ampify.playlists.move(id, entries, { before: entry })
await Ampify.playlists.remove(id, entries)
await Ampify.playlists.edit(id, { name, description })
```

- An element only changes the playlists it made, `mine` in the list. It cannot delete one: the user does, in Apple Music.
- `entry` names a place in the playlist, so a song that is there twice has two. Moving a song gives it a new one.
- Songs moved in one call keep the order they have. To reorder, move them one run at a time.
- Apple Music writes its library file about 15 seconds after a change. Until then `list` and `tracks` show the state
  before it, and a new playlist is `null`.
- `cover` is required: a JPEG or PNG of 4 MB at most, from Apple or a host of your manifest, over https. An error named
  `CoverRefused` means that the picture could not be used, and that nothing was made.
- 1000 songs or entries per call. A change Apple refuses rejects the promise with Apple's error number.
- Apple adds the songs to the library too, unless the user turned off **Add & Delete Playlist Songs** in Apple Music's
  **Settings > Advanced**.
- Writing needs Apple Music 1.1795 or newer, and the interface process.

## Go to the song

```js
Ampify.ui.goTo("album")            // or "artist", "song" (since 1.6.9)
```

Opens Apple Music's page for the song playing; `"song"` selects its row without playing it. It answers `true` once
asked, and the log says when it fails. Interface process only; check that the function exists.
