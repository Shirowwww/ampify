#pragma once

// Ampify's audio platform in AMPLibraryAgent.exe, where Apple Music decodes and renders the sound. Hooks reach what it
// renders:
//  - stereo: the WASAPI render client (IAudioRenderClient), float32 samples, after the player volume;
//  - Dolby Atmos: the spatial audio objects, one mono buffer per object, before the slider volume.
// On those samples run the gain (a policy's, such as the Atmos leveler's, times the elements'), Ampify.audio's
// equalizer and the soft knee; the live loudness and the analysis read them (src/core/audio/sample_path.hpp).
// The player volume is followed through AVCFPlayerSetVolume, and set the same way for Ampify.player.setVolume.
// Every hook goes through src/win/system/hook.hpp, whose guard refuses CoreFP, CoreADI64 and FairPlay. Not compiled on Linux.

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../../core/base/journal.hpp"

namespace ampify::audio {
struct SharedAudio;
}

namespace ampify::win::audio_hooks {

// Every line of the platform and of the leveler starts with it: the bench's live cases read them. Named after the
// leveler, which held the platform until the split; renaming it means changing those cases in the same commit.
constexpr const char* kJournalPrefix = "Atmos: ";

// CoreMedia's time, as AVFoundationCF returns it by value: AutoMix's clock, the leveler's song lengths.
struct CMTime {
    std::int64_t value;
    std::int32_t timescale;
    std::uint32_t flags;
    std::int64_t epoch;
};
constexpr std::uint32_t kTimeValid = 1;
constexpr std::uint32_t kTimeNotFinite = 4 | 8 | 16;  // positive infinity, negative infinity, indefinite

// A gain policy on the sample path: the Atmos leveler (extensions/atmos-leveler). The Feed and rate calls come from the
// audio threads, which must never wait: a policy that cannot take its lock at once skips the block.
class GainPolicy {
public:
    virtual ~GainPolicy() = default;

    // Once Apple's modules are loaded, before the hooks go in. False: the policy is left out and the gain stays 1.
    virtual bool Prepare() = 0;

    // The rate of the stereo stream, or of the spatial objects, once a stream of that kind is seen.
    virtual void StreamRate(int sampleRate) = 0;
    virtual void ObjectRate(int sampleRate) = 0;

    // True while the policy gains the sound (the leveler switched on): each new spatial stream then fades in from its
    // first frame, before the policy's gain for it comes. Any thread.
    virtual bool Leveling() = 0;

    // Stereo samples before the gain, with the player volume `playerVolume` already in them.
    virtual void FeedStream(const float* samples, size_t frames, float playerVolume) = 0;
    // The spatial objects of one update pass, before the gain and the slider volume: power per frame and peak.
    virtual void FeedObjects(const std::vector<double>& framePower, float peak) = 0;

    // About every 300 ms, on the platform's thread: the linear gain the hooks apply from now on.
    virtual float Poll() = 0;
};

// The policy that Start prepares and the hooks feed. Set before Start; it lives until the process exits.
void SetPolicy(GainPolicy* policy);

// Waiting: Windows has no output to play on (headphones not connected yet), or Apple's modules are late. Nothing was
// hooked, and the sharing loop (audio_sharing.cpp) starts them again until it works.
enum class StartResult { Placed, AlreadyPlaced, Waiting, Failed };

// Waits for Apple's audio modules (up to 60 s), hooks the player volume and the audio, then runs the poll thread.
// The hooks stay until the process exits; a later call finds them in place. Call it off the interface's paths.
StartResult Start(Journal& journal);

// The same, for the sound alone (a theme's bars(n), Ampify.audio in the interface) when no policy started them.
bool StartSoundHooks(Journal& journal);

bool Placed();
bool WaitingToStart();

// Called every 100 ms or so while something works on the samples. A song that played before the hooks were in goes out on
// a stream they never saw: Apple's player is sent to where it is, once, and opens one they follow.
void FollowSongUnderWay();

// Sets Apple's player volume (0 to 1), as Apple does itself. False until Apple has set a volume since the hook is in
// place (the player is not known yet). Apple's own slider is not redrawn: it shows the value until Apple moves it.
bool SetPlayerVolume(double volume);

// The speed of Apple's player (player_rate.cpp), 0.5 to 2: taken at once by the player that plays, and by the next
// play otherwise (through AutoMix's hook on AVCFPlayerSetRate). False outside that range or without Apple's player.
bool SetPlaybackRate(double rate);
double PlaybackRate();
// Whether the pitch follows that speed, as a record played faster, or stays (the default).
void SetPitchFollowsRate(bool follows);
// Called every 100 ms or so: Apple's clock stands still when a song starts at another speed, until the rate changes.
void KeepClockMoving();

// Tells the interface the bits of the song playing (WriteSongBits), read from its stream's format: Apple often leaves them
// out. Called on the sharing thread; does little until the song changes.
void ShareSongBits(audio::SharedAudio& block);

// The player Apple Music set a volume on last, retained for the caller (CFRelease), or null.
void* RetainFollowedPlayer();

// True while the stereo stream carried sound in the last half second.
bool SoundIsPlaying();

// The export `name` of a loaded module, as a function of type Fn. False when the module or the export is missing.
template <typename Fn>
bool FindExport(const wchar_t* module, const char* name, Fn& out) {
    HMODULE handle = GetModuleHandleW(module);
    FARPROC address = handle ? GetProcAddress(handle, name) : nullptr;
    if (!address) return false;
    std::memcpy(&out, &address, sizeof(out));  // a function address of another type: copied, not cast
    return true;
}

}  // namespace ampify::win::audio_hooks
