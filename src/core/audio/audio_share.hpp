#pragma once

// What AMPLibraryAgent.exe, where the audio is rendered, shares with AppleMusic.exe, where the interface is: the
// newest analysis frame, the tempo, the loudness and the player volume, in a small block of shared memory. The
// interface process asks for the analysis by writing a deadline into the block; the engine runs it only while that
// deadline is ahead, so nothing is analysed when no theme or element of the interface wants it.
//
// Portable: the block is plain memory here. src/win/audio/audio_sharing.* maps it between the two processes. Numbers
// only: never a sample.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "analysis.hpp"
#include "audio_host.hpp"
#include "beat_pulse.hpp"

namespace ampify::audio {

struct SharedAudio {
    static constexpr uint32_t kMagic = 0x41414D50;  // "PMAA": the block is Ampify's
    // Raised when a field moves. It also names the mapping, so builds of two layouts never map the same block, and a
    // reader that finds another layout in it anyway reads nothing.
    static constexpr uint32_t kLayout = 11;
    static constexpr size_t kMaxBands = 32;

    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> layout;
    std::atomic<uint32_t> sequence;  // odd while the engine writes: a reader retries. One writer at a time
    uint32_t bandCount;
    float bandsDb[kMaxBands];
    float bandHz[kMaxBands];  // centre of each band at the engine's live rate
    float rms;
    float peak;
    double bpm;         // 0 when not known
    double confidence;
    double volume;      // NaN when not seen yet
    double momentary;   // NaN when unknown
    double shortTerm;   // NaN when unknown
    uint64_t frames;    // frames written since the engine started
    int64_t frameAtMs;  // GetTickCount64 in both processes, so the times compare
    int64_t statusAtMs;
    std::atomic<int64_t> wantedUntilMs;       // the analysis, written by the interface
    std::atomic<int64_t> soundWantedUntilMs;  // the sample hooks only: the volume, AutoMix

    // Sing: the interface asks, the engine answers. Plain atomics, no sequence of the block: each field stands alone.
    // The request is written before its sequence moves, so an engine that sees a new sequence reads the new request.
    std::atomic<uint32_t> singRequestSequence;
    std::atomic<uint32_t> singRequestMode;        // SingMode
    std::atomic<uint32_t> singRequestVoiceMilli;  // 0..1000: the share of the singer's voice left in the mix
    std::atomic<uint32_t> singMode;               // SingMode in effect
    std::atomic<uint32_t> singPhase;              // SingPhase
    std::atomic<uint32_t> singProgressMilli;      // 0..1000, while downloading or loading
    std::atomic<uint32_t> singDelayMs;            // how long the sound is held back
    std::atomic<uint32_t> singStudio;             // SingStudio
    std::atomic<uint32_t> singReason;             // SingReason
    std::atomic<uint32_t> singRequestModel;       // SingModel: the voice model studio mode runs
    std::atomic<uint32_t> singRequestMusicMilli;  // 0..1000: the share of the music left (the singer alone at 0)
    std::atomic<uint32_t> singRequestEngine;      // SingEngine: what runs the model (Auto picks)
    std::atomic<uint32_t> singEngine;             // SingEngine running the model now, Auto while none is
    std::atomic<uint32_t> singWindowMicros;       // the model's average time for one window, 0 while not known
    std::atomic<uint32_t> singEngineNote;         // SingEngineNote: why the engine asked for is not the one running

    // The speed of Apple's player, in thousandths (1000: normal). The interface asks, the engine applies and says.
    std::atomic<uint32_t> rateRequestMilli;  // 0 until asked
    std::atomic<uint32_t> rateMilli;         // 0 until the engine applied one
    // Whether the pitch follows that speed: kPitchKept or kPitchFollows, 0 until asked or applied.
    std::atomic<uint32_t> pitchRequest;
    std::atomic<uint32_t> pitchMode;
    static constexpr uint32_t kPitchKept = 1;
    static constexpr uint32_t kPitchFollows = 2;

    // AutoMix: when its mix began to be heard (GetTickCount64), 0 while none is. The engine writes it, and the
    // interface shows the mix on Apple's progress line meanwhile.
    std::atomic<int64_t> mixHeardSinceMs;

    // The newest hit of the bass, written on the audio thread as it is found. The count moves last.
    std::atomic<uint32_t> beatCount;
    std::atomic<uint32_t> beatForceMilli;
    std::atomic<int64_t> beatAtMs;  // when it plays

    // The bits of the lossless song the engine plays, which Apple often leaves out: its catalog id times 256, plus the
    // bits. One value, so a reader never takes one song's bits for another's. 0 when not known.
    std::atomic<uint64_t> songBits;
};

enum class SingMode : uint32_t { Off = 0, Light = 1, Studio = 2 };
enum class SingPhase : uint32_t { Off = 0, Downloading = 1, Loading = 2, Buffering = 3, On = 4, Failed = 5 };
enum class SingModel : uint32_t { Standard = 0, Precise = 1 };
enum class SingStudio : uint32_t { Unknown = 0, Yes = 1, No = 2 };  // can this PC run the studio quality
// What runs the voice model: Auto picks the fastest one in place (TensorRT, then CUDA, then DirectML).
enum class SingEngine : uint32_t { Auto = 0, DirectMl = 1, Cuda = 2, TensorRt = 3 };
enum class SingEngineNote : uint32_t { None = 0, DownloadFailed = 1, LoadFailed = 2 };
// 5 is not used again: Ampify 1.5.0 alone gave it, while AutoMix mixed.
enum class SingReason : uint32_t {
    None = 0, NoGraphicsCard = 1, DownloadFailed = 2, ModelFailed = 3, DolbyAtmos = 4, TooSlow = 6,
    SampleRate = 7  // the output's: studio mode does not run at it
};

struct SingRequest {
    SingMode mode = SingMode::Off;
    double voice = 0;       // 0..1
    SingModel model = SingModel::Standard;
    double music = 1;       // 0..1: below 1, the music is turned down instead and the singer stays
    uint32_t sequence = 0;  // moves with each request, so the engine sees a repeat of the same one
    SingEngine engine = SingEngine::Auto;
};

struct SingStatus {
    SingMode mode = SingMode::Off;
    SingPhase phase = SingPhase::Off;
    double progress = 0;  // 0..1
    double delaySeconds = 0;
    SingStudio studio = SingStudio::Unknown;
    SingReason reason = SingReason::None;
    SingEngine engine = SingEngine::Auto;  // running the model; Auto while none is
    double windowMs = 0;                   // the model's average time for one window, 0 while not known
    SingEngineNote engineNote = SingEngineNote::None;
};

// Takes an unused block (all zero) for this layout. False when another program's data is there: leave it alone.
bool ClaimShared(SharedAudio& block);
// True when the block holds this layout: the writers check it before each write.
bool SharedUsable(const SharedAudio& block);

// Engine side.
void WriteSharedFrame(SharedAudio& block, const AnalysisFrame& frame, const TempoEstimate& tempo,
                      const std::vector<double>& bandFrequencies, int64_t nowMs);
// Atomics only, outside the block's sequence: the audio thread calls it.
void WriteSharedBeat(SharedAudio& block, float force, int64_t atMs);
void WriteSharedStatus(SharedAudio& block, std::optional<double> volume, const LoudnessReading& loudness, int64_t nowMs);
bool SharedWanted(const SharedAudio& block, int64_t nowMs);
// What works on the song's own samples: the analysis, Sing, a speed.
bool SamplesWanted(const SharedAudio& block, int64_t nowMs);
bool SoundWanted(const SharedAudio& block, int64_t nowMs);  // the hooks, for the samples or for the volume and AutoMix

// The bits of the song `catalogId`. The engine writes them, 0 or an id that is not a number for "not known"; the
// interface reads 0 for any other song than the one the engine plays.
void WriteSongBits(SharedAudio& block, std::string_view catalogId, int bits);
int ReadSongBits(const SharedAudio& block, std::string_view catalogId);

// Interface side: keeps the analysis running for the next 2 s; DemandSound, only the hooks that see the volume (and
// Apple's player: AutoMix asks for them from the engine).
void DemandShared(SharedAudio& block, int64_t nowMs);
void DemandSound(SharedAudio& block, int64_t nowMs);

// Sing. The interface writes the request; the engine reads it and writes the status. Values out of range are clamped on
// the way in, and read back as off or none when the block holds something else. False when the block is not usable.
bool WriteSingRequest(SharedAudio& block, SingMode mode, double voice, SingModel model = SingModel::Standard,
                      double music = 1.0, SingEngine engine = SingEngine::Auto);
bool ReadSingRequest(const SharedAudio& block, SingRequest& out);
bool WriteSingStatus(SharedAudio& block, const SingStatus& status);
bool ReadSingStatus(const SharedAudio& block, SingStatus& out);

struct SharedAudioReading {
    std::optional<AnalysisFrame> frame;  // the newest frame, while it is less than 300 ms old (the music plays)
    uint64_t frames = 0;                 // count of frames written: a new value is a new frame
    std::vector<double> bandFrequencies;  // of the last frame written, fresh or not; empty before the first
    TempoEstimate tempo;
    std::optional<double> volume;
    LoudnessReading loudness;  // empty when older than kLoudnessFreshMs
};

// False when the block is not readable now (another layout, or a write that lasted through every retry).
bool ReadShared(const SharedAudio& block, int64_t nowMs, SharedAudioReading& out);

BeatHit ReadSharedBeat(const SharedAudio& block);

}  // namespace ampify::audio
