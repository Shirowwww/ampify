---
title: "API: AutoMix"
description: Play the end of one song into the next with a mixing plan of volumes, bass, filters and effects.
---

# API: AutoMix

*Preview.* Permission `audio.mix`, engine process only. You give a plan, Ampify plays it.

```js
const { next, current } = Ampify.automix.state();
if (next && current && current.duration) {
  const end = current.duration - 5;
  Ampify.automix.schedule({ next: next.name, bStart: 0, keys: [[end - 8, 1, 0], [end, 0, 1]] });
}
```

The `automix` extension plans mixes from [Apple's analysis](api-player.md#music-analysis) of both songs. Ampify shows
"Mixing" on the progress line while a mix is heard.

## Functions

```js
Ampify.automix.state()             // { available, playing, current, next, mix, features }
Ampify.automix.schedule(plan)      // { ok: true } or { ok: false, reason }
Ampify.automix.cancel(reason)
Ampify.automix.preferStereo(want)  // true once the wish reached Apple's player (since 1.5.2)
```

`current` and `next` are `null` or `{ name, id, storefront, time, duration, atmos }`.

| Field | Value |
|---|---|
| `name` | The song's stream address without its query; a plan's `next` |
| `id`, `storefront` | Catalog id and store number (143442 is France), or `null` |
| `time`, `duration` | Seconds, 0 while unknown |
| `atmos` | In Dolby Atmos, or `null` until loaded (usual for `next`) |

`mix` is `{ phase, next, reason, stepErrorDb, seeks }`. `phase` is `idle`, `waiting`, `preparing`, `aligning`, `ready`,
`taking over`, `mixing`, `recovering`, `done` or `failed` (see `reason`). `stepErrorDb` measures the second player's
match with Apple's sound, `null` until measured.

## Plans

`{ next, bStart, keys, rate, rateFrom, echo, loop, gate, voiceOut, reverb, glideTo, curves,
remix }`. Times are seconds in the
current song; `bStart` is where the next song starts, in its own time.

Hand a plan over at least 14 s ahead. A plan whose mix has not begun is replaced by the next one. Pause, seek, skip or a
queue change cancels it, and Apple's player goes on alone.

### Keys

2 to 64 points in time order, at most 60 s apart, before both songs end. The current song must last 3 s past the last key
(3.3 s when sped up; when slowed, add the mix length times `1 - rate`).

| Form | Extra numbers |
|---|---|
| `[time, vol, nextVol]` | From `[t, 1, 0]` to `[t2, 0, 1]` |
| `+ bass, nextBass` | 1 kept, 0 cut below 150 Hz; the last key keeps the next song's bass |
| `+ filter, nextFilter` | 0 none. Current: high-pass 20 Hz to 2 kHz. Next: low-pass 20 kHz to 400 Hz |
| `+ cross, nextCross` | 0 none. Current: low-pass 20 kHz to 30 Hz. Next: high-pass 2 Hz to 16 kHz |

The last key leaves the next song unfiltered. Volumes keep a constant power between keys; the crossover moves in a
straight line, so both songs can play at full volume while one hands over its sound.

Two keys at the same time, `[[t, 1, 0], [t, 0, 1]]`, make a **cut**: no overlap and no `rate`, and `t` may be the very
end of the song.

### Speed

`rate` (0.9 to 1.1) is the current song's speed during the mix, pitch unchanged. It ramps from `rateFrom`, at most 30 s
before the first key. Key times stay in the song's own time.

With `glideTo`, both songs change speed instead: from the first key to `glideTo`, the current song goes from its own speed
to `rate` (0.7 to 1.4) and the next one from `1 / rate` to its own, on one beat all along. Without a loop or a gate, and
not with Dolby Atmos.

### Curves

`curves` draws what keys cannot: `volume` and `nextVolume` (0 to 1) take the place of the keys' volumes, `lowPass`,
`nextLowPass`, `highPass` and `nextHighPass` filter each song at 12 dB an octave, in hertz (10 to 20000). Each is up to
16 points `[time, value]` or `[time, value, power]`. The power shapes the way to the next point: 1 is straight, 2 starts
slowly, -2 ends slowly, 0.5 and -0.5 are an equal-power fade in and out. The current song's volume must end at 0, the next
song at full volume and unfiltered (low-pass 20000, high-pass 10).

### Effects

| Option | Shape |
|---|---|
| `echo` | `{ from, to, delay, feedback, level, rises, lowPass, grow, fade }` |
| `loop` | `{ from, length, rolls }` |
| `gate` | `{ beats, on, duck, until }` |
| `voiceOut` | `{ from, to, keep }` |
| `reverb` | `{ from, to, send }` |
| `remix` | `{ tempo, current, next }` |

**`echo`** repeats the current song from `from` to `to`, and the repeats ring on after it is gone. `delay` is 0.05 to 2
s, `feedback` 0 to 0.9, `level` over 0 up to 2 (default 0.7). Repeats fade out, 8 s after the last key at most. With
`rises: true` the song goes into it more and more, from nothing at `from` to all of it at `to`. `lowPass` (10 to 20000 Hz)
replaces the filters the repeats go through. `grow: [from, to]` brings the echo in from silence, and `fade: [from, to]`
takes it away within the mix.

**`loop`** repeats `length` seconds (0.2 to 8) starting at `from`, until the mix ends. Song time runs on, so later keys
may pass the end of the song. The loop ends a second before the song does. `rolls` (up to 8) is `[[at, length], ...]`:
each shortens the loop (0.03 s or more), on a turn of the previous one.

**`gate`** brings the next song in as stabs. `beats` (up to 128, ordered, in current-song time) each open it for `on`
seconds (0.02 to 2), while the current song dips by `duck` (0 to 1). From `until` it plays normally.

**`voiceOut`** turns the current singer down from `from` to `to`, to `keep` (0 to 1). Not on a cut or on Dolby Atmos.

**`reverb`** sends the current song into a reverb of 5 s, from none at `from` to `send` (0 to 1) at `to` and on. It
follows the song's volume and ends with it. Not on a cut or on Dolby Atmos.

**`remix`** puts effects on either song in time with the beat. `tempo` is the current song's own, in beats a minute (20 to
300), counted from the first key; its effects follow its speed. The next song's count `rate` times as many, and with
`glideTo` it takes `filters` and `reverb` only. An effect is on from its `from` to the last key, the repeater to its `to`,
and is heard before the song's volume. Bold fields are curves, as in `curves`. Refused on a cut, ignored on Dolby Atmos.

| Effect | Shape |
|---|---|
| `filters`, two at most | `{ from, type, ` **`hertz`**`, ` **`resonance`** ` }`: `type` is `"high"` or `"low"`, resonance 0 to 1, 0 if left out |
| `repeater` | `{ from, to, beats }`: the piece playing at `from`, over and over. `beats` is `[[at, length], ...]`, 1/16 to 8 beats |
| `gate` | `{ from, beats, ` **`depth`** ` }`: open for the first half of every `beats` (1/16 to 64), shut by `depth` for the rest |
| `flanger` | `{ from, beats, feedback, depth, center, ` **`mix`** ` }`: one sweep there and back takes `beats` (1/16 to 64), feedback 0 to 0.9 |
| `delay` | `{ from, beats, feedback, ` **`level`** ` }`: repeats `beats` apart (1/16 to 4), feedback 0 to 0.9 |
| `reverb` | `{ from, seconds, level, ` **`send`** ` }`: `seconds` (0.05 to 60) to fade by 60 dB |

The song goes through the repeater first, then through the rest in the order they come on.

## Features

Test `state().features` before using anything beyond volumes, bass and speed. An older kernel has no list and ignores or
refuses the rest.

| Feature | Gives | Added after |
|---|---|---|
| `cut`, `filter`, `echo`, `loop` | Those above | 1.5.4 |
| `crossover` | Nine-number keys | 1.5.7 |
| `gate`, `roll` | `gate` and `rolls` | 1.5.9 |
| `voice-out` | `voiceOut` | 1.8.1 |
| `reverb` | `reverb` | 1.9.2 |
| `glide`, `curves` | `glideTo`, `curves` | 1.9.2 |
| `echo-fade` | `rises`, `lowPass`, `grow` and `fade` of `echo` | 1.9.2 |
| `remix` | `remix` | 1.9.2 |
| `atmos` | Mixing Dolby Atmos songs | In 1.8.0 |

## Dolby Atmos

With the `atmos` feature, Atmos songs mix in and out; only a cut is refused while the current song plays in Atmos.
Since 1.9.3, so is a mix whose last key falls less than 2.1 s before the end of that song (2.4 s when sped up; when slowed,
add the mix length times `1 - rate`): its sound stops with it.

Without it, a plan is refused while the current song is in Atmos, and an Atmos next song comes in late and loud. Check
`audioTraits` in the catalog and skip such songs.

`preferStereo(true)` asks for stereo versions so those songs can mix. It applies from the next time Apple Music starts
playing, never to a song already in Atmos. `false`, or stopping the element, gives the choice back unless Sing's Light
quality still needs it. Check that the function exists.
