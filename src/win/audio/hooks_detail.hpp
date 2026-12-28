#pragma once

// What the files of the audio hooks share among themselves: the journal, and the casts between functions and plain
// addresses. Not for code outside src/win/audio/.

#include <cstring>
#include <mutex>
#include <string>

#include "../../core/base/journal.hpp"
#include "../system/win_common.hpp"
#include "apple_facts.hpp"

namespace ampify::audio {
class StreamSpeed;
struct ObjectBuffer;
}

namespace ampify::win::audio_hooks::detail {

void SetJournal(Journal& journal);
void Note(const std::string& message);  // with kJournalPrefix; nothing before SetJournal

// kPlayerDllName (facts/apple.json) as GetModuleHandleW takes it.
inline const wchar_t* PlayerDllWide() {
    static const std::wstring name = ampify::win::FromUtf8(kPlayerDllName);
    return name.c_str();
}

// A number for the log, with a fixed number of decimals.
std::string Fixed(double value, int decimals);

// The address of a function as a plain pointer, without a cast the compiler would warn about.
template <typename Fn>
void* AddressOf(Fn fn) {
    void* address = nullptr;
    std::memcpy(&address, &fn, sizeof(address));
    return address;
}

// The other way round: a plain pointer called as a function of type Fn.
template <typename Fn>
Fn FromAddress(void* address) {
    Fn fn = nullptr;
    std::memcpy(&fn, &address, sizeof(fn));
    return fn;
}

// The player volume (player_volume.cpp), for the hooks.
bool ResolvePlayerApi();     // CFRetain and CFRelease, which following the player needs
bool HookPlayerVolume();     // AVCFPlayerSetVolume in every module that imports it
float SpeedFor(float rate);  // what AVCFPlayerSetRate's hook passes on for Apple's rate: the speed for a 1
// Apple's stereo stream played at that speed by Ampify (player_rate.cpp): Apple's player sends its sound at the normal
// speed whatever its rate. The hooks ask it for the frames the speed needs, give it StreamSpeedNow()'s staging buffer
// to write them into, and play them into Windows' buffer, one audio thread at a time (StreamSpeedLock).
// A new stream followed, from GetService: allocates. `next`: it is the one AutoMix armed its next song for.
void PrepareStreamSpeed(int sampleRate, unsigned bufferFrames, bool next);
audio::StreamSpeed* StreamSpeedNow();  // null at the normal speed or without one for the stream; audio thread
double StreamSpeedValue();
unsigned StreamSpeedAsks(unsigned space, unsigned most);  // Apple's frames wanted for that much room; audio thread
// Apple's frames just played at it, the seconds of the song still held back and those waiting in Windows' buffer; audio
// thread. Asked for a moment longer than the glide, until its clock is known for good (StreamClockCounted).
void StreamSpeedPlayed(unsigned frames, double held, double waiting);
bool StreamClockCounted();
// The stream of AutoMix's next song (PrepareStreamSpeed's `next`), sent to `start`, begins at the speed `from` and comes
// to its own evenly over its first `seconds`; a moment later it leaves its StreamSpeed (StreamGlideOver: Straighten, then
// EndStreamGlide). An armed one is forgotten with DisarmStreamGlide; SettleStreamGlide brings one under way to its own
// speed within two seconds.
void ArmStreamGlide(const void* song, double start, double from, double seconds);
void DisarmStreamGlide();
void SettleStreamGlide();
bool StreamGlideOver();
void EndStreamGlide();  // audio thread; KeepClockMoving journals it
double GlideClockAhead(const void* song);  // seconds Apple's clock of that song is ahead of its sound; under 0, behind
bool GlideClockKnown();                    // a glide is over and left the clock of the song that plays off
void KeepOwnEnd();                         // that song's end, by its clock (automix.cpp)
bool PitchFollowsSpeed();
std::mutex& StreamSpeedLock();
void RefreshPlayerVolume();  // Apple's player applies its volume again, from another thread
float LastPlayerVolume();    // what Apple Music set on its player last; until then, the slider's stored value
void PublishStoredVolume();  // the slider's value from Apple's preferences, until the player has one. Poll thread
void FollowPlayerIfNone(void* player);  // Apple's player found after it was made, followed while no other is

// AutoMix (automix.cpp): Apple's queue player followed, and what ends a mix (pause, seek, skip) watched.
void StartAutoMixWatch();
// Apple's Sound Enhancer and equalizer (sound_effects.cpp). From the start, before Apple makes its tap.
void WatchSoundEffects();
// A tap that gives another item of the song the effects of `apples`, Apple's tap. Released by the caller; null when
// that tap is not one of those seen.
const void* CreateEffectsTap(const void* apples);
bool AutoMixOpen();  // a mix is being prepared or played: the two calls below have work to do
// One block of a stream, on its audio thread, in place. `stream` is the stream's number (each new one gets the
// next), `queued` is how many frames Windows had not taken from it yet (mix_deck.hpp), `channels` interleaved: 2, or
// one per Dolby Atmos object.
// `empty`: frames of nothing it starts with, -1 when its samples tell (DeckBlock).
void AutoMixMain(float* samples, unsigned frames, int rate, std::uint64_t stream, unsigned queued,
                 int channels = 2, std::int64_t empty = -1);  // Apple's
// The second player's: its sound comes in (`silent`: none), the old song goes out. False when that is silence.
bool AutoMixTail(float* samples, unsigned frames, int rate, bool silent, std::uint64_t stream, unsigned queued,
                 int channels = 2);
int AutoMixTailChannels();  // of the one stream the deck plays the old song in; its second player may open others
// What the deck's last block of the old song was, for Sing: what is left of its voice (the plan's voiceOut, 1 without
// one or without a mix) and its time there (-1 when the deck sent none of it).
float AutoMixTailVoice();
double AutoMixTailTime();

// The second player's streams (audio_hooks.cpp). While they are expected, every new render client is the second
// player's: what it writes goes to AutoMixTail, what AutoMixTail leaves is what Windows gets, and it does not
// become the stream Ampify meters. One the deck cannot take (another rate) is kept silent, never heard as it comes.
// Apple's player makes a stream of its own at each song and at each seek, and the second player one when it starts,
// at each seek and whenever it moves to another version of the song as it plays (20/11/2026: one at 96 kHz, taken
// for Apple's, played the song 19 dB over it). Once a switch is armed, only the first new stream from about its time
// on is Apple's (ExpectAppleStreamIn).
// shortcut: a stream past the slots is not followed and plays as decoded until the mix's next tick ends the mix;
// reuse the slots of streams that stopped if a mix ever makes that many (one at the start and per seek, up to 5).
inline constexpr int kTailStreamSlots = 16;  // of one mix: the second player's start, each seek, other versions
void ExpectTailStreams(bool expected);  // false: the ones seen are kept, a new stream is Apple's again
// A switch is armed: the first new stream from `seconds` from now on is Apple's, for the next song; any other the
// second player's, as before.
void ExpectAppleStreamIn(double seconds);
void ForgetTailStreams();               // the mix is over
// A mix called off: Apple's stream fades out from `from` to `to` seconds of the song from now (automix::CallOffGain),
// until Apple's player makes its next stream (the next song, or a seek). `to` <= 0: no fade, the one under way ends.
void FadeAppleOut(double from, double to);
bool TailStreamsClaimed();              // one or more seen, and none that could not be taken
int MainStreamRate();                   // the rate of Apple's stereo stream, 0 when there is none to mix into
// What the deck mixes into: Apple's Dolby Atmos objects while its spatial stream plays (one channel per object),
// otherwise its stereo stream. Rate 0 when there is neither.
struct StreamLayout {
    int rate = 0;
    int channels = 2;
};
StreamLayout MainLayout();
// The song that plays began before the hooks, on a stream they never saw: Apple's player is sent to where it is and
// opens another. Once in the process, for a stream they cannot follow would stay so.
bool ReopenSongUnderWay();

// Spatial streams (spatial_probe.cpp), numbered as they open. One that opens while the second player's streams are
// expected (`claimed`, as for stereo streams), or while a second player is tried beside a playing stream
// (ExpectGhostSpatial), is the second player's. With the probe on, what they do is written to the journal.
void SpatialProbe(bool on);
bool SpatialProbeOn();
void ExpectGhostSpatial(bool expected);
bool SpatialStreamOpened(const void* stream, bool claimed);  // true: the second player's
void SpatialObjectOpened(const void* stream, bool items, int type, long result);
struct SpatialRole {
    std::uint64_t number = 0;  // 0: a stream opened before the hooks
    bool ghost = false;
};
// One update pass of a spatial stream, before Ampify's steps: its number and whose it is.
SpatialRole SpatialPassProbed(const void* stream, const audio::ObjectBuffer* objects, size_t count, unsigned frames,
                              unsigned available);
int AppleSpatialObjects();  // objects in the last pass of Apple's spatial stream, 0 when none passed just now
void StereoBlockProbed(std::uint64_t stream, bool audible);  // Apple's stereo stream

// Dolby Atmos through the deck (spatial_mix.cpp), on each stream's own thread, in place. Apple's pass: its objects
// before the leveler. The second player's: what the deck gives back, gained like Apple's, or silence; false then.
// `items`: each object's metadata items in this pass (object_items.hpp), null for one without.
void SpatialMainPass(const SpatialRole& role, const audio::ObjectBuffer* objects, void* const* items, size_t count,
                     unsigned frames, int rate);
bool SpatialTailPass(const SpatialRole& role, const audio::ObjectBuffer* objects, void* const* items, size_t count,
                     unsigned frames, int rate, double gain);

// Sing's studio mode holds the sound back (sing.cpp): Apple's player is told that much earlier a time
// (AVCFPlayerItemGetCurrentTime), so that its lyrics and position follow what is heard. It reads its time when it
// starts, pauses or jumps; JumpInPlace makes it jump to where it is. automix.cpp holds the player, so both live there.
void HoldClockBack(double seconds);  // 0: Apple's own time again
bool JumpInPlace(double back);       // to `back` seconds before where it is; false when the player is not known yet
const void* CurrentSong();           // the item Apple's queue plays, only to compare; null when not known
// That item and its time (Apple's own, not held back), for Sing's voice gate; with `identify`, who it is too (a copy of
// its asset's options: only when the song changed). False when Apple's player is not known or plays nothing.
struct SongNow {
    const void* item = nullptr;  // only to compare
    double time = 0;             // seconds, as heard after a glide (GlideClockAhead)
    double clock = 0;            // as Apple's clock says
    double end = -1;             // where Apple's player leaves it: its end, or a mix's switch; -1 when not known
    std::string catalogId;       // empty outside the catalog or when not asked
    std::string storefront;      // Apple's number for the store, such as 143442
};
bool SongPlayingNow(SongNow& out, bool identify);
// Sing on: Apple's player is to prefer the songs' stereo versions. Asked at once while the song there is known to be in
// stereo or there is none, otherwise once one is or when Apple makes its next queue; Apple's choice comes back at once,
// or once the mix under way is over.
void WantStereo(bool want);
// A speed other than normal asks for the songs' stereo versions too: Ampify plays the stereo stream at that speed.
void SpeedWantsStereo(bool want);
// An output set to stereo in the settings asks for them too (output_stereo.cpp). Called again while it holds.
void OutputWantsStereo(bool want);
// Stereo asked for before Apple's player was known, or during a Dolby Atmos song, goes to it once that is safe, and
// Apple's own choice given back during a mix goes to it after the mix (HoldStereo). For whoever asks once and not again.
void KeepStereoWish();
void SpeedPlayerPauses();
// Sent to a point of a song, Apple's clock is right there: what GlideClockAhead took off that song goes. Null: the song
// that plays, whichever it is.
void SpeedPlayerSeeks(const void* song);
void SpeedPlayerPlays();  // Apple's player was told to play: its clock is set going again (KeepClockMoving)
// Sing (sing.cpp), called from the hooks: one block of Apple's stereo stream, in place, on its audio thread; and a
// seek or a skip, after which what is held back belongs to another moment of the song.
void StartSing();  // once the hooks are in: Sing's thread follows what the interface asks
void SingMain(float* samples, unsigned frames, int rate);
// One block of the deck's stream (AutoMix's old song), in place, `heard` false when the deck gave silence (then
// `samples` is written over). True when sound goes out: in studio mode, what it holds plays on after the deck.
bool SingTail(float* samples, unsigned frames, int rate, bool heard);
// The same two on Dolby Atmos objects, interleaved, for studio mode alone: light mode needs the stereo image. `items`
// has one entry per channel, whose places are held back with the sound.
void SingObjects(std::uint64_t stream, float* samples, unsigned frames, int rate, int channels, void* const* items);
bool SingTailObjects(float* samples, unsigned frames, int rate, int channels, void* const* items, bool heard);
// Apple's sound comes out of this spatial stream now, not of its stereo one.
void SingHearsObjects(std::uint64_t stream, int rate);
void SingSeeked();
void SingPaused();  // after Apple's player paused
void SingPlays();   // before Apple's player plays
// Apple's local file player (local_player.cpp): its output unit started, reset (what it queued dropped: a pause, a
// skip or a move in the song) and stopped (a second after a pause).
void StartLocalPlayerWatch();
void SingLocalPlays();    // before it starts
void SingLocalReset();    // after it reset
void SingLocalStopped();  // after it stopped
bool SingHoldsSound();  // studio mode on: Apple's silent blocks are played through it, so what it holds is heard
double SingLag();       // seconds studio mode holds the sound back, 0 when off: a mix waits that long to end
void SingTailNewMix();  // a mix's second player starts or stops: nothing the deck's stream held before is played
void SingTailDrop();    // what the deck's stream holds goes now, after a short fade: the user moved on

// Diagnostic (output_record.cpp): while record.on exists in the kit, what the stereo stream sends goes to a WAV file.
void RecordOutput(const float* samples, unsigned frames, int rate);  // audio thread, after Ampify's steps
void PollRecording();                                                // poll thread

}  // namespace ampify::win::audio_hooks::detail
