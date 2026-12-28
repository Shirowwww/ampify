---
title: "API: audio"
description: Read levels and loudness, set gain and equalizer, and drive Sing, the karaoke mode.
---

# API: audio

*Preview.* Listen to the sound, shape it, or turn the singer down.

```js
Ampify.audio.onFrame(({ rms }) => Ampify.log(rms.toFixed(2)));  // permission audio.analyze
```

Sound is processed in the engine (`"processes": ["engine"]`).

| From the interface | Result |
|---|---|
| `onFrame`, `analyze`, `loudness`, `volume`, `sing` | Work; readings lag about 100 ms |
| `setGainDb` | Returns 0 |
| `eq` | Setters return `false`, `bands()` is empty |

## Levels

```js
Ampify.audio.onFrame(fn)        // fn({ bands, rms, peak, time }), up to 20 times a second
Ampify.audio.analyze()          // { tempo, confidence, loudness, rms, peak, bands, frequencies }
Ampify.audio.loudness()         // { momentary, shortTerm } in LUFS, or null
Ampify.audio.volume()           // player gain 0 to 1, or null; permission player.read
```

- `bands`: 16 log-spaced bands from 40 Hz to 16 kHz, 0 (-80 dBFS) to 1 (0 dBFS). `rms` and `peak` are linear.
- Loudness follows BS.1770 (400 ms and 3 s), measured before gain and equalizer.
- `volume()` is usually known once the first song starts. Slider position p gives a gain of 30 × (p − 1) dB.
- Scripts get numbers only, never samples.

## Gain and equalizer

```js
Ampify.audio.setGainDb(db)                // permission audio.gain; capped by audio.maxGainDb
Ampify.audio.eq.setBand(index, gainDb)    // permission audio.eq; 10 bands, 31 Hz to 16 kHz, +/- 12 dB
Ampify.audio.eq.preset(name)              // "flat", "rock", "jazz", "bass-booster"...
Ampify.audio.eq.reset()
Ampify.audio.eq.bands()                   // [{ frequency, gainDb, q, type }]
Ampify.audio.eq.presets()                 // preset names
```

The gain resets when the element stops. Order: gain, equalizer, soft limiter. One equalizer per process: the last element
to set it wins.

## Sing

Permission `audio.sing`. Sing turns the singer's voice down, from either process. Example:
[`sing`](../../extensions/sing/).

```js
Ampify.audio.sing.set({ mode, voice, music, model, engine })  // true once the request is written
Ampify.audio.sing.state()
Ampify.audio.sing.onChange(fn)    // fn(state); returns the unsubscribe
```

| Option | Values |
|---|---|
| `mode` | `off`, `light`, `studio` |
| `voice` | 0 to 1: how much of the voice stays |
| `music` | 0 to 1: the rest, default 1 (since 1.5.6); `voice: 1, music: 0` keeps the singer alone |
| `model` | `standard` (default) or `precise` |
| `engine` | `auto` (default), `directml`, `cuda`, `tensorrt` (since 1.7.0) |

A value outside these throws `RangeError`. Options left out keep their last value. Where there is no audio, `set` answers
`false` and `state()` says `off`.

**Light** removes the voice only during sung lines, using Apple's analysis of the song; without it, it removes all along
(since 1.8.1).

**Studio** is better and runs on the graphics card. It delays the sound by `delay` seconds so lyrics stay in step, and
starts with that silence after a seek or a song change.

| Model | Download and needs |
|---|---|
| `standard` | Light, short delay (UVR MDX-Net Voc_FT) |
| `precise` | Less voice left; 465 MB, 1.5 s more delay, RTX 2060, RTX 3050, RX 6600 or better, about 1.6 GB of GPU memory |

| Engine | Note |
|---|---|
| `directml` | Any graphics card |
| `cuda` | NVIDIA, much faster; about 1.6 GB download |
| `tensorrt` | NVIDIA, faster still; 510 MB more, prepares each model for a few minutes |
| `auto` | Fastest one already downloaded; never downloads |

An engine that cannot be downloaded or run falls back to the next.

### State

`{ available, mode, voice, music, model, engine, phase, progress, delay, reason, installed, downloadSize, running,
windowMs, engineNote, nvidia }`. `mode` to `engine` are what you asked; the rest is what happens.

| Field | Value |
|---|---|
| `phase` | `off`, `downloading`, `loading`, `buffering`, `on`, `failed` |
| `progress` | 0 to 1 while downloading or loading |
| `available` | Whether Studio can run on this PC; `null` until known |
| `installed`, `downloadSize` | Files of the asked model ready (or `null`); bytes left to download |
| `running` | Engine in use, or `null` |
| `windowMs` | Average time the model takes per window, 0 until timed |
| `engineNote` | `none`, `download-failed`, `load-failed` |
| `nvidia` | Whether there is an NVIDIA card, or `null` |
| `reason` | `none`, `no-graphics-card`, `download-failed`, `model-failed`, `dolby-atmos`, `too-slow`, `sample-rate` |

With `too-slow`, the card cannot keep up: Light plays until you ask for Studio again or pick the other model.
With `sample-rate`, Studio does not run at the output's rate (a headset in a call, at 16 kHz): Light plays until the
output is back at 44.1 to 192 kHz.

Studio works on songs in stereo and in Dolby Atmos (since 1.8.8), which stay in Atmos. Light needs their stereo version: a
song already playing in Atmos keeps playing as is (`dolby-atmos`), and stereo applies from the next time Apple Music
starts playing. Leaving Light gives Atmos back.
