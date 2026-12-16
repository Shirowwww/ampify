# Apple Music's player engine (AVFoundationCF): what a mix can use

Measured on 12/11/2026 with Apple Music 1.1792.39942.0, a stereo output at 96 kHz, catalog songs (HLS streams). Each
point was checked in the agent's journal and in recordings of the output (`record.on`, below), not only in the API's
answers. AutoMix (`src/win/audio/automix.cpp`, `src/core/automix/`) is built on the "works" list.

## Apple's queue player

- One `AVCFQueuePlayer` in `AMPLibraryAgent.exe`, made when playback first starts:
  `AVCFQueuePlayerCreateWithPlayerItemsAndOptions(NULL, NULL, options, notificationQueue)`.
  - `options` is a temporary dictionary (`AVCFPlayerAppliesMediaSelectionCriteriaAutomaticallyKey` among its three
    keys): `CFRetain` it to make another player with it later; a freed copy crashed the agent in `objc.dll`.
  - `notificationQueue` is a libdispatch queue (`com.apple.iTunes.ITAVCF`), not a CoreFoundation object: `CFRetain` on
    it crashes the agent in `objc.dll` too.
  - When Apple Music starts, the agent restores the last session and often makes this player before the kernel is in
    (seen on most starts on 2026-11-17): the hook on its creation never fires. The player is then found by the first
    control Apple sends it (`AVCFPlayerSetRate`, a seek, `AVCFQueuePlayerRemoveItem`...), `CFGetTypeID` against
    `AVCFQueuePlayerGetTypeID`. Its options and notification queue stay unknown, so no second player can be made like
    it in that session.
- The next button removes the song that plays (`AVCFQueuePlayerRemoveItem`), then calls
  `AVCFQueuePlayerRemoveAllItems` and inserts the queue again; it never calls `AVCFQueuePlayerAdvanceToNextItem`
  (2026-11-17). The previous button, a few seconds into a song, seeks it to 0.
- A few seconds after a song starts, Apple inserts the next one (`AVCFQueuePlayerInsertItem` after the current item),
  then calls `AVCFPlayerSetRate(player, 1)`. When a song ends it calls `AVCFPlayerItemSetAudioTapProcessor(item, NULL)`
  twice on it. It never calls the audio mix or volume ramp functions.
- With "repeat one" (the button reads « Répéter un élément »), the next item is the same song again (same stream
  address). The button's name is the current mode: « Ne pas répéter », « Tout répéter », « Répéter un élément ».
- Items are `AVCFURLAsset`s on HLS: `https://aod.itunes.apple.com/itunes-assets/HLSMusic.../P<number>_lossless.m3u8`.
  The `P` number is not the song's catalog id (one of them is an audiobook's). The catalog id is in the asset's
  creation options (`AVCFURLAssetCopyCreationOptions`), under `AVCFURLAssetAlternativeConfigurationOptionsKey`:
  `MediaIdentifier` = `aadamid=1607320391,adamid=1607320391,sadamid=1607320391,`, `StorefrontID` = `143442-3,42`
  (143442 is France).
- The player supports overlapped playback (`AVCFPlayerGetSupportsAdvanceTimeForOverlappedPlayback` is true).

## Local files: another player

Local files (the « Fichiers locaux » playlist, files imported into the library) never reach AVFoundationCF (checked on
2026-11-17): no item, player, rate, seek or time call goes through its imports, and Media Foundation's media engine
is not used either. The agent decodes them itself (`AudioConverterNew`, `AudioCodec*`) and plays them through a
CoreAudioToolbox output unit, all called from `AMPLibraryAgent.exe`:

- play: `AudioConverterNew`, then `AudioOutputUnitStart(unit)`;
- pause: `AudioUnitReset(unit, global, 0)` (the sound stops at once), then `AudioOutputUnitStop(unit)` a second later;
- next, or a local song picked while one plays: `AudioUnitReset` and a new converter, with no stop and no start;
- a catalog song after a local one: the same reset, the stop a second later, then the queue player.

The sound goes out on the same stereo stream as the queue player's (CoreAudioToolbox's render thread). So Sing follows
these three calls (`src/win/audio/local_player.cpp`): a reset holds studio mode, a stop says it was a pause, and sound
with no start after a reset is another place in a song. The leveler's journal shows these songs as « variant none (a
player the leveler does not follow) ». Apple's clock for them is not read through `AVCFPlayerItemGetCurrentTime`, so
studio mode's delay is not taken off their position.

Such a song waits in the queue player's queue as an item like the others, its catalog id 0 (`adamid=0`), but when its
turn comes Apple changes the queue and plays it with the player above (20/11/2026: a mix into one ended at the switch,
"the queue changed", and the current song lost its last 6 s). AutoMix does not mix into a song outside the catalog.

## Works

- **A switch at an exact point**: `AVCFPlayerItemSetForwardPlaybackEndTime(current, tA)` and a seek of the next item
  to `tB`. The queue moves on at `tA`, and the next song is heard **60 or 70 ms late** (see "Streams" for where the
  time goes). AutoMix seeks the next song that much further, counts the delay in samples at each mix and makes up for
  the lower median of the last eight: the next song then lands within 5 ms of its point (13 ms seen once), and the
  journal's figure is the recording's (-4.98 ms said, -5.0 ms recorded). An invalid time (flags 0) as the end time
  removes it, but **taking an end back while the song plays costs 60 to 130 ms of digital silence** (recorded
  01/12/2026, 14 times out of 14, 0.3 s and 8 s before the end alike; the song's own duration as the end does the
  same). Setting an end, or seeking the next item, costs nothing. A mix called off before it is heard therefore leaves
  the end armed and lets Apple's player cut on it (issue #15).
- At its armed end, Apple's agent sometimes removes the old item from the queue (`AVCFQueuePlayerRemoveItem`) a second
  after the switch rather than advancing: taken as the switch, like its advance there (01/12/2026).
- At that end time the queue moves on by itself, and Apple's agent now and then calls
  `AVCFQueuePlayerAdvanceToNextItem` as well, right then (once in a dozen mixes, 20/11/2026). Taken for the user's
  skip, it ended the mix and sent the next song back to its start; the kernel takes an advance within 0.5 s of the end
  it gave as the switch itself.
- **Apple's player holds its lock 180 to 370 ms at a time** while it loads or switches (517 ms once, right at a
  switch, 20/11/2026): a call into it from another thread (the song's time, the current item) waits that long. The
  mix thread gives the deck its gains 0.8 s ahead (a point every 40 ms, and each key where it falls), which the deck
  plays on its own, so a mix stays in step through such a stall; and Apple's song held at its end is not taken for a
  missed switch before its time is 0.5 s past the switch point.
- `AVCFPlayerItemSeekToTime` seeks with an infinite tolerance (`CoreMedia.dll` ordinal 718 as both tolerances, seen
  in its code); `AVCFPlayerItemSeekToTimeWithTolerance(item, time, before, after)` with zero tolerances is exact: the
  item starts on the very frame asked for.
- Apple's agent imports `AVCFPlayerItemSeekToTime`, `...WithTolerance`, `...WithCompletionCallback`,
  `...WithToleranceAndCompletionCallback` and `...SeekToDateWithCompletionCallback`, and never `AVCFPlayerSeekToTime`.
  Its progress bar seeks with `...WithTolerance` (2026-11-16): a hook on the other two alone misses every such move.
  Play and pause go through `AVCFPlayerSetRate` only (1 and 0).
- **Apple's position comes from `AVCFPlayerItemGetCurrentTime`**, read when the song plays, pauses or is moved; the
  interface counts on from there. Hooking that import to return an earlier time moves the position, the progress bar
  and the lyrics back by as much (Sing's studio mode, 2026-11-16: the position shown stayed within 45 to 120 ms of the
  sound heard, inside the noise of the SMTC readings). A seek of the item to where it is makes Apple read it again.
  That time runs about 150 ms behind the samples Apple writes to WASAPI at that moment, so a seek to it plays the last
  150 ms again.
- While paused, Apple's stream keeps running: a delay line in the audio hook would play on after the pause. Its
  blocks are then flagged silent; Sing's studio mode (2026-11-17) takes them as zeros and stops reading its delay
  line, so playing again goes on from where the sound stopped, at once.
- **Overlapped playback**: `AVCFPlayerItemSetAdvanceTimeForOverlappedPlayback(current, t)` starts the next item at
  `t` while the current one goes on to its end (or its forward end time). Both play at full volume, in exact step.
- **A second player** on Apple's own asset: `AVCFPlayerItemCreateWithAsset(NULL, asset, queue)` and
  `AVCFPlayerCreateWithPlayerItemAndOptions(NULL, item, options, queue)`, with Apple's options and queue. It plays the
  protected stream through Apple's own path (nothing of FairPlay is touched), into a WASAPI stream of its own.
- **Clocks**: `AVCFPlayerGetCurrentTime` and `AVCFPlayerItemGetCurrentTime` of two players, read back to back, give
  the gap between them; it matched the delay of the copy heard in the recording to 0.2 ms, and stayed within 0.05 ms
  for 20 s.
- **Seeking a playing player** lands about 100 ms behind its target (measured: 96.0, 101.9, 105.0, 100.1, 99.6 ms)
  and seconds late on a stream that is still loading (3.4 s seen). Its first start, from a fresh item, takes 0.3 to
  2 s. AutoMix no longer seeks it into step: it sends it two to four seconds ahead (one seek as a rule, four at most)
  and delays its samples itself, by the lag at which Apple's last quarter second is found in them.
- **`AVCFPlayerSetVolume`** sets one player's volume, smoothly at a hundred changes a second.

## Streams: where each song's samples can be reached

Measured on 12/11/2026 by hooking `IAudioClient::GetService` and `IAudioRenderClient::ReleaseBuffer` in the agent and
by recording the default output (WASAPI loopback) while a song was mixed into itself.

- Every player renders into its own shared-mode stream (float, the device's rate), and makes **a new stream for each
  song and at each seek**. So each song's samples pass alone through `ReleaseBuffer`: gain, filters and time
  stretching can be put on one song only, which the player's own taps and audio mixes refuse (below).
- A new render client often gets the **address of the one just released**. Telling streams apart by address misses
  the switch; AutoMix numbers them as `GetService` hands them out.
- Windows takes 960 frames per pass at 96 kHz (10 ms). A stream's first block is 2112 frames, the next ones 192.
- At a switch (end time on the current item, next item sought), counted in samples and confirmed by the recording:
  the old stream sounds up to its last sample; the new one gets its first block 768 or 1728 frames later (8 or 18 ms,
  it alternates); it begins with 2114 empty frames (22 ms); and the next song is heard **30.0 ms** after that count
  says (the same on four switches and three target points: +0, +13 and +200 ms). 60 or 70 ms in all, 78 ms seen once
  with a stretched song.
- The two players' own clocks do not tell this delay: read at the switch they gave 18 to 59 ms for a delay that the
  recording showed fixed.
- The same at 48 kHz (480 frames a pass), 20/11/2026, 15 switches: the new stream's first block 384 frames (8 ms)
  after the old stream's last sample 13 times, 864 (18 ms) and 1344 (28 ms) once each, then 1057 empty frames (22 ms):
  60.02 ms in all with the 30 ms not seen in the samples, now and then one or two passes more. A next song that starts
  with digital silence of its own adds it to the count ("B.A.C": 55 ms more). The kernel makes up for the lower median
  of the last eight delays, which one late switch or one silent start does not move; the mean it used before moved
  by 16 ms after "B.A.C" and brought the next beat mix in that early. When the next song still lands 3 to 60 ms off
  its point in a mix where the current song is stretched, the deck sets that song back or forward by as much, over a
  second at the same pitch, so that the beats meet again.
- The second player makes a new stream at its start, at each seek, and also **when it moves to another version of
  the song as it plays** (20/11/2026: from 48 to 96 kHz, seconds before the switch). Until then every new stream after
  the switch was armed counted as Apple's: that one, the song as decoded at full volume, played 19 dB over the music
  for 7 s (issue #10). Since, a new stream is Apple's only once, from a second before the switch is due; any other is
  the second player's, and one the deck cannot take (another rate) is kept silent and ends the mix.
- The two players each resample a 44.1 kHz song to the stream's rate from where they started, so the second
  player's copy can lie up to half a sample from Apple's. On bright songs that is far over the whole band (copies
  half a sample apart differ by -7.5 dB at worst, 0.87 alike sample for sample) and close under a few kilohertz
  (-21.6 dB at worst through two one-pole low-passes at 2.5 kHz), while a lost block or a wrong place is above 0 dB
  in any band (six real songs resampled in a script, 20/11/2026). The deck therefore compares its copy under 2.5 kHz,
  and looks for Apple's sound between the second player's samples too (eighths of a sample, a windowed sinc): found
  that way, real copies match at 0.999 to 1.000 and their level is exact, where a match of 0.958 had set it 1.3 % low.
- Those figures are for a 96 kHz stream. Half a sample is twice as long at 48 kHz, and under the same 2.5 kHz it
  measures 6 dB worse: -15 dB on white noise, -14.4 and -17.2 dB on loud dance music in a report (issue #15), where
  the session's -18 dB limit called good mixes off. The band is now set as a share of the stream's rate (2.5 kHz at
  96 kHz, 1.25 kHz at 48 kHz), so that the same fraction of a sample measures the same at every rate (08/12/2026).
- The copy can also slide away from Apple's sound while both play. In a report from a laptop on its own sound chip
  (issue #15, 11/12/2026), every mix that failed showed it: the copy measured -24 dB when found, -15 dB seven seconds
  later, the error growing in step with the time since it was found (2.86 times larger after 2.84 times as long), so
  about a frame every two or three seconds at 48 kHz. One of the two players follows another clock than the other:
  the second player is sent to the default output by its identifier, Apple's is not. Never seen on a USB headset whose
  clock follows the PC's. The deck now measures its copy a frame either side too, and moves a frame when one side is
  clearly nearer and the other far off (a slide makes the error grow with the square of the distance; another
  decoder's copy or a wrong place is as far either side). It does so only while its copy is not heard, and the
  journal says how many frames it followed.
- Not the cause, measured on 11/12/2026 at 48 kHz: the version each player decodes. The second player always ended on
  Apple's own (lossless, variant index 3), `AVCFPlayerItemSetVariantIndex` set to 1 or 2 before it played changed
  nothing, and a second player held to AAC (preferences 0) against Apple's lossless still measured -29 to -43 dB, and
  every mix went through. AVFoundationCF has no setter for a peak bit rate, nor any access to a player's clock (only
  `AVCFPlayerCopyAudioDeviceUID` and `AVCFPlayerSetAudioDeviceUID`).
- What this allows, measured on the recorded output: the second player's copy of the current song replaces Apple's
  to the sample (100 ms crossfade between the two streams, residual -15 to -27 dB from the two decoders); a song
  stretched by +6 % plays 1.060 times faster at the same pitch (+0 cent, -0.1 dB, no more clicks than the plain song)
  and one stretched by -6 % ends its ramp 234 to 310 ms behind (248 expected); a low shelf at 150 Hz takes 29.7 dB off
  20-60 Hz, 23.8 dB off 60-100 Hz, 17.5 dB off 100-150 Hz and leaves everything above 500 Hz alone.
- The second player's stream stops about a second after it reaches the end of the song, and the deck only sends
  sound out through that stream. A mix ending 0.25 s before the end of the song, with the second player 1.98 s
  ahead, failed 0.3 s before its last key ("the second player stopped"); ending 3.1 s before the end it played out.
  Until 20/11/2026 a plan had to leave the song that long after its last key (`RoomAfter`), so no mix ever reached a
  song's last three seconds. Since, the kernel pauses the second player `kGhostEndMargin` (0.3 s) before the end of
  the song, whatever the phase, and a plan may end that close to it (0.6 s for a stretched song, whose stretch reads
  0.3 s ahead): the deck plays out what it holds through the paused stream (next point).
- A **paused** second player keeps its stream: Windows goes on taking silent blocks from it (2.82 s of them counted
  after `AVCFPlayerPause`, 18/11/2026), so the deck can still send sound out after the second player stops giving
  any. Measured with Sing's Studio (2.8 s held back) on a mix ending 3.15 s before the end of the song: playing on, the
  second player reached the end and its stream fell to digital silence 28.46 s into the recording, as predicted,
  cutting the end of the fade, whose leftovers then came out at the start of the next mix. Paused at the last key, the
  fade decayed to its end. The kernel pauses it (`QuietGhost`) when what is still to play (Sing's hold, an echo's
  repeats) would outlast the song, and once the deck holds a plan's loop.

## Dolby Atmos

- A song that plays in Dolby Atmos has no stereo stream at all: Windows gets spatial objects
  ([atmos-loudness.md](atmos-loudness.md)). Nothing above reaches it, so AutoMix mixes neither out of nor into it.
- Apple's player picks the version when the song starts. Before that the next item has no tracks, so its format
  cannot be read: the kernel's `atmos` field of the next song stays `null`. The same song came out in stereo once and
  in Atmos five times on the same PC and settings.
- `AVCFPlayerItemSetAllowedAudioSpatializationFormats` (Apple always passes 4) and
  `AVCFPlayerItemSetVariantPreferences` (4, then 7) do not decide it: with 0 or 3 for the first, or 0 for the second
  (which only took the lossless version away), the song still played in Atmos.
- What does decide it (2026-11-16): `AVCFPlayerSetMultichannelAudioStrategy` on Apple's queue player. Apple sets
  `AVCFPlayerMultichannelAudioStrategy_MatchMultichannelTrackPreferenceToAudioDevice` as a song plays.
  `..._PreferStereo` set on a queue Apple just made, before its first song plays, makes every song take its stereo
  version from its start (Billie Eilish, HIT ME HARD AND SOFT, 17/11/2026: a stream at 96 kHz fed about 100 times a
  second, sound and position as usual).
- Never change it to stereo under a song that plays or loads in Dolby Atmos (17/11/2026, Apple Music 1.1792.39942.0).
  Apple's player then takes the stereo version on a stream it feeds about 10 times a second, then only with silence
  after 3 to 4 s, while its position runs three to four times too fast (1:50 to 2:06 in 4 s); with the following
  song's stream it may stall at 0:00 instead. It does so with or without a seek after the change, paused or playing,
  set just before or just after a skip, and without any of Ampify's audio hooks: it is Apple Music's. Pause and play
  do not cure it; the next song does, once the change is older than the song. Apple's own Dolby Atmos setting
  (Settings > Playback) leaves the song playing and the one already queued in Atmos. Sing therefore asks for stereo
  only on a new queue, or while the song there is known to be in stereo and no song waiting in the queue is already
  loaded in Atmos (`WantStereo`, `src/win/audio/automix.cpp`), and AutoMix's second player gets the same strategy
  when it is made. The next song counts too (29/11/2026): Sing turned on while it was loaded in Atmos, and after a
  skip it played silent, the lyrics racing, without colouring the words.
- Back to Apple's strategy under a stereo version of an Atmos song, without a seek: the song goes on in Atmos within
  0.3 s, position as usual.
- A song sometimes starts in stereo with Apple's own strategy.
- An item made without variant preferences (0) plays the stream's first, lossy version. The second player's item so
  takes those of Apple's item (`AVCFPlayerItemGetVariantPreferences`, then `Set`): measured, Apple's item on variant
  `ek6n0nusx` with preferences 7, the second player's on `j2lqjiv2c` with 0 before, both on `ek6n0nusx` with 7 after
  (`AVCFPlayerItemCopyCurrentStableVariantID`). The two copies of a song still differ by -28 to -39 dB on some
  songs and -66 dB on others, with the same variant: the cause is not the version, and is not found.
- What the window shows at a mix (captures every 150 ms, 2026-11-12): title, cover, list highlight and time change
  in one frame, as at a song that ends by itself; the lyrics panes show "Loading" for about 0.4 s, then the line of
  the point the next song starts from. Apple's time display runs late at every song start, mix or not: it shows
  0:01 about 2 s in.
- A mix into an Atmos song, as recorded before the deck took objects: the song came in 0.1 to 0.7 s late (a spatial
  stream is activated for it) and at full volume. The `automix` extension reads `audioTraits` in the catalog
  (`"atmos"` when the song has an Atmos version) and remembers whether such songs play in Atmos on this PC: a kernel
  without the `atmos` feature still gets no mix there.
- Stereo into Atmos, or Atmos into stereo (2026-12-16): Apple's stream for the next song has other channels and
  another rate (16 objects at 48 kHz against a stereo stream at 96 kHz). The deck still puts the plan's gains on it,
  counting its frames at its own rate; once the old song's sound ends, the next one was recorded identical to the
  song played alone, to 0.0 dB.
- Paused, a player's spatial stream stops passing. To keep the old song's stream once nothing more is needed of
  its sound, the second player is slowed to a quarter speed instead: its stream went on passing for 5 s and more.
- A spatial stream's update passes do not stay on one thread (2026-12-16, Dolby Atmos for Headphones): the second
  player's ran on six of the audio engine's threads within 1.5 s, more once Apple opened another stream. Never
  keep a stream's state per thread. The deck once did: each move began its gain again with the -12 dB fade-in, and
  for two seconds after a take-over the old song was up to 10 dB too low.
- Apple's player volume is put on its objects after the update pass (no `ISpatialAudioObject::SetVolume` call is
  seen). The pass reads them as decoded. A second player at full volume is heard that much louder (7.4 dB at a
  volume of 0.422), so the deck gives its objects the volume itself.
- Setting an end on the playing Atmos song (`forwardPlaybackEndTime`), or seeking the next song in the queue,
  stops the song's objects within 0.1 s. Apple then opens a stream of 10 near-silent objects (the next song made
  ready). So the deck takes the song over before the switch is armed. Seeking the next song only once the
  current one is taken out of the queue avoids that, but the next song then starts cold, and the second player's
  sound broke up for 2 s.

## Does not work on Apple Music's streams

- Audio mixes (`AVCFPlayerItemSetAudioMix` with `AVCFAudioMixInputParametersSetVolumeRamp`): taken, read back
  (`AVCFAudioMixInputParametersGetVolumeRamp`), never heard. A player item gets its tracks only once it plays.
- Processing taps (`MTAudioProcessingTapCreate`, on the item with `AVCFPlayerItemSetAudioTapProcessor` or in an audio
  mix): never called. iOS has the same limit for HLS. Effects go on the song's own stream instead (above).
- `AVCFPlayerItemTrackSetEnabled(track, false)`: no effect.
- `AVCFPlayerSetRate` other than 1 on the second player: its sound jumps back 80 to 280 ms at each change (seen in
  the recording). AutoMix stretches the samples itself (`src/core/automix/tempo_stretch.cpp`, Signalsmith Stretch).
- `AVCFPlayerItemSetAudioMix(item, NULL)` crashes the agent (`AVFoundationCF.dll` + 0x5ebce): set an empty mix.
- `AVCFPlayerSetRate` other than 1 on Apple's own player moves its clock only (2026-12-15, 1.1792 and 1.1795): the
  sound written to WASAPI stays at the normal speed. Recorded at 0.5x, the bars repeat every 4.67 s as at 1x; the
  position runs at half speed, then jumps to where the sound is once the rate goes back to 1 (issue #20).
- The pitch following the speed: an audio mix whose input parameters ask for `AVCFAudioTimePitchAlgorithmVarispeed`
  (`AVCFAudioMixInputParametersSetAudioTimePitchAlgorithm`, the only time-pitch setter AVFoundationCF exports) is
  taken and never heard either (0.00 semitone apart at 1.25x; 2026-11-24, a stereo stream).

## The speed, played by Ampify (1.7.1)

Apple's player writes as many frames as `IAudioClient::GetCurrentPadding` says there is room for. At a speed other
than 1, Ampify (`src/win/audio/audio_hooks.cpp`, `src/core/audio/stream_speed.cpp`):
- reports room for `space x speed` frames; Apple writes them into a staging buffer Ampify hands out from
  `GetBuffer`, and `ReleaseBuffer` plays them into Windows' real buffer at the speed: Signalsmith Stretch keeps the
  pitch, a Catmull-Rom resampler lets it follow the speed as a record does;
- keeps one original per vtable entry: `IAudioClient` and `IAudioClient3` hold different `GetCurrentPadding`s, and
  calling the wrong one through a shared pointer made every write of Windows fail;
- tells Windows' own `GetBuffer` the true padding: it reads it through the hooked entry, and with the padding at the
  speed it refused the real room (`AUDCLNT_E_BUFFER_TOO_LARGE`, 0x88890006);
- asks for the songs' stereo versions, as Sing does: Dolby Atmos objects are not on this path.
Measured on 1.1795 (2026-12-15): at 0.5x Apple writes 48,000 frames a second of a 96 kHz stream, exactly half; the
position follows without a jump; the pitch is the same as at 1x (pitch kept) or an octave down (pitch following).
When a song starts, or Apple plays again, at another speed, Apple's clock stands nearly still until its rate changes;
Ampify moves the rate 2% for 300 ms, 2.5 s after each start (`KeepClockMoving`, `player_rate.cpp`).
- Loudness info: Apple only sets `{"adjust to album loudness": true}` on its items.

## Apple's analysis of a song

- `https://amp-api.music.apple.com/v1/catalog/<country>/songs/<id>?include=audio-analysis&extend[audio-analysis]=fades,loudnessCurve`,
  with the web player's token (`authorization: Bearer <token>`, `origin: https://music.apple.com`). The token is a
  JWT (`eyJ...`) in the player script that music.apple.com's pages load (`/assets/index~<hash>.js`); the one read on
  12/11/2026 was issued for 70 days. The extension keeps it five days and drops it on a 401 or 403.
- Its attributes: `beats` (`beatsInMilliseconds`, `barsInMilliseconds`), `bpm` (`main`, `beginning`, `ending`),
  `danceability` (same three parts), `fades` (`fadeIn`, `fadeOut`: start and end in ms), `loudness.main` (`value`,
  `peak`, `range`), `loudnessCurve.value` (one value every half second, a second's window each), `vocalActivity`
  (spans with a `strength`), `key`, `energy`, `acousticness`, `melodicness`, `valence`.
- `key` is `{ beginning, ending, main }`, each `{ tonic, mode }` (`"D"`, `"minor"`), missing on some songs.
- The song's structure comes only when asked for: `include=audio-analysis,flexml-analysis`. Its `videoEvents` has two
  lists of the same length, `timeInSeconds` and `score`: 200 is a beat, 400 a bar, 600 and more a phrase, 800 and
  more a section. It also has `entryPoints` and `exitPoints`.
- The beat grid follows the song: one whose intro is slower has longer bars there (3.35 to 3.39 s, then 3.20 s from
  16.7 s on), and the recorded sound repeats at exactly those lengths (845 ms a beat in the intro, 800.0 ms after).
  The `bpm` values are rounded and say less than the bars.
- Fade-outs are loose: one song's says 161.6 to 166.7 s, while its loudness curve drops 15 dB within a second of
  162.3 s. The curve says where a song really falls silent.
- Tempos rarely match: on 49 pairs of songs in a row in the French chart, one pair was within 3 % of each other.
- Since the grid moves, one speed fitted to the tempo near the end of A and the start of B lets the beats drift
  apart over a mix (16/11/2026, 2,337 beat mixes planned between the songs of six charts, from Apple's grids alone):
  half of them drifted past 34 ms somewhere, one in ten past 227 ms. Taking the speed from the very bars mixed, and
  keeping a mix only when every beat of the sparser grid falls within 25 ms of one of the other's, gives 15 ms at the
  median and 22 ms in the worst tenth; a fifth of those pairs swap on a bar instead.
- One switch of 16/11/2026 counted 200 ms instead of 60-70 (B 135 ms behind its point, "Newjack" into "Phantom",
  a variant named by a 64-digit hash rather than the usual short one). Not seen again yet: the learned delay only
  adapts from the second mix of a session, so a stream that switches late puts the first mix off the beat. Since
  20/11/2026 one such switch no longer moves the delay made up for in the mixes after it (the lower median above).

## Signatures (x64)

- `CMTime` is `{int64 value; int32 timescale; uint32 flags; int64 epoch}`, passed by value (by pointer in the ABI).
- `MTAudioProcessingTapCallbacks` is packed to 4 bytes: version (0) at 0, clientInfo at 4, init 0x0C, finalize 0x14,
  prepare 0x1C, unprepare 0x24, process 0x2C (required). The creation flags must be exactly 1 (pre effects) or 2
  (post effects). Windows has no `MTAudioProcessingTapGetStorage`.

## How it was measured

- `record.on` in the Ampify folder: `src/win/audio/output_record.cpp` writes what the stereo stream sends to
  `logs\output-<time>.wav` (float, the device's rate, two minutes at most) once the file goes.
- A copy of the song inside the recording (the second player at another point of the same song) shows as an
  autocorrelation peak: its lag is the true gap between the players. The same "echo test" measures a mix: with
  "repeat one", a plan that brings the song in again half a second behind itself, both at 0.7 for three seconds,
  puts the peak at 500 ms plus whatever the next song's start missed by (0.4 against 0.15 elsewhere; no peak outside
  the mix).
- A mix's loudness: the quietest second inside the mix against the songs before and after it. Over the end of a song
  that dies out within a second (Apple's fade-out said five), a six-second crossfade fell 8.5 dB; the crossfade that
  ends where the loudness curve falls silent fell 0.3 dB. On 49 pairs of Apple's French chart, the planner's own
  estimate from the loudness curves gives a median of 0.9 dB.
- What is heard, whatever the stream it comes from: a WASAPI loopback recording of the default output. A song mixed
  into itself at a known point shows the switch delay as the lag between the two copies; a recording of the same
  songs without a mix gives each song's gain along a mix by least squares, band by band for the filters.
- Beat grids fitted to the onsets of a recording settle a tempo, not a phase: on rap, the low band and the full band
  put the same grid half a beat apart.
- The calls were tried from the agent's poll thread through `GetProcAddress`, with the trace of Apple's own calls
  (an import hook per function) in the same journal.
