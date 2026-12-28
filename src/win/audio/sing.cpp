// Sing in AMPLibraryAgent.exe: the singer's voice turned down in Apple's stereo stream or, in studio mode, in each
// object of its Dolby Atmos stream, as Apple Music Sing does on the iPhone. Light mode filters the centre of the stereo
// image in the voice's band, at once. Studio mode separates the voice on the graphics card (sing_model.cpp) with one of
// two models (src/core/sing/vocal_model.hpp): the standard one, UVR's Voc_FT, or the precise one, Kim's Mel-Band
// RoFormer. Either needs the sound held back a moment: Apple's player is told that much earlier a time (automix.cpp),
// so its lyrics stay on what is heard. While AutoMix mixes, the old song plays in a stream of its own (the deck's),
// which gets the same treatment and the same delay.
// Light mode only takes the voice out where Apple's analysis of the song hears one (core_sing::SungSpans, fetched
// here), and the light filter also turns the old song's singer down during a mix when the plan asks (voiceOut), with
// Sing off as well.
//
// Threads: the audio threads call SingMain and SingTail for each block and never wait; Sing's own thread follows the
// request the interface writes in the shared block, prepares studio mode (download, model) and runs the model.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../core/player/apple_web.hpp"
#include "../../core/audio/audio_share.hpp"
#include "../../core/base/json.hpp"
#include "../../core/sing/engine_choice.hpp"
#include "../../core/sing/light_filter.hpp"
#include "../../core/sing/pace_watch.hpp"
#include "../../core/sing/studio_stream.hpp"
#include "../../core/sing/vocal_splitter.hpp"
#include "../../core/sing/voice_gate.hpp"
#include "../../core/kit/sing_pack.hpp"
#include "../system/kit_command.hpp"
#include "../system/win_common.hpp"
#include "../system/win_host.hpp"
#include "audio_sharing.hpp"
#include "hooks_detail.hpp"
#include "nvidia_card.hpp"
#include "object_items.hpp"
#include "sing_model.hpp"

namespace ampify::win::audio_hooks {

namespace {

using namespace std::chrono_literals;
using detail::Fixed;
using detail::Note;
namespace core_sing = ampify::sing;
using Fade = core_sing::StudioStream::Fade;

// The thread's pace while studio mode is on and nothing is due: a window comes every 0.4 s or more.
constexpr auto kTick = 25ms;
constexpr auto kRequestEvery = 100ms;   // how often the interface's request is read, and the pace otherwise
// Studio mode off this long: the model leaves the graphics card, to be loaded again (about a second) when asked.
constexpr auto kModelRests = 2min;
constexpr int kRates[] = {44100, 48000, 88200, 96000, 176400, 192000};

enum class Mode : int { Off = 0, Light = 1, Studio = 2 };

using Studios = std::array<std::atomic<core_sing::StudioStream*>, std::size(kRates)>;
constexpr size_t kModelCount = std::size(core_sing::kModels);
using ModelStudios = std::array<Studios, kModelCount>;

// The most Dolby Atmos objects studio mode takes: what Apple's player sends (measured 15/12/2026, 16 to 16).
constexpr size_t kObjects = 16;

// Read by the audio threads for each block.
std::atomic<int> g_mode{static_cast<int>(Mode::Off)};
std::atomic<float> g_voice{1.0f};
std::atomic<float> g_music{1.0f};  // below 1: the music turned down, the singer alone at 0
// The model studio mode runs, an index of core_sing::kModels. Changed only while studio mode is off, so an audio
// thread in studio mode always meets the streams of the model being run.
std::atomic<int> g_model{0};
std::atomic<bool> g_paused{false};  // Apple's player paused, as seen through AVCFPlayerSetRate
// Apple's local file player (local_player.cpp) dropped what it queued and was not stopped since: a pause, which a stop
// follows, or a skip or a move in the song, after which it sounds again with no start. That sound is another place
// in a song: the audio thread drops what studio mode held then.
constexpr float kSilentSample = 1e-6f;
std::atomic<bool> g_localMoved{false};
std::atomic<bool> g_localMoveSeen{false};  // set by the audio thread, noted by Sing's thread
const char kLocalSong = 0;                 // g_pausedOn while the local file player is paused: its address
// One studio stream per model and rate, built by Sing's thread, never freed: an audio thread may hold one at any time.
struct StudioStore {
    size_t objects;                // 0: stereo
    ModelStudios byModel{};
    std::atomic<int> wanted{0};    // a rate an audio thread met with no stream yet, built at Sing's next tick
};
StudioStore g_stereo{0};           // Apple's stereo stream
StudioStore g_stereoTail{0};       // the deck's
StudioStore g_atmos{kObjects};     // Apple's Dolby Atmos stream
StudioStore g_atmosTail{kObjects};  // the deck's
StudioStore* const kStores[] = {&g_stereo, &g_atmos, &g_stereoTail, &g_atmosTail};
// Which of Apple's two streams sounded last: one may pass silence on while the other plays the song.
std::atomic<bool> g_inObjects{false};
std::atomic<int> g_objectsRate{0};  // of the spatial stream that sounded last: a paused one passes nothing to ask
// What a stream still held when the other kind took the song over: its end, given out on the silence it passes then.
struct Leftover {
    core_sing::StudioStream* studio = nullptr;
    std::int64_t quiet = 0;  // frames of silence passed since
};
Leftover g_stereoLeft;               // Apple's stereo thread only
Leftover g_objectsLeft;              // under g_objectsBusy
// A seek may open a spatial stream before the old one stops: only the last to sound goes through the studio stream.
std::atomic<std::uint64_t> g_objectsStream{0};
std::atomic<double> g_objectsHeardAt{0};
constexpr double kStreamLeft = 0.3;  // seconds of silence after which an older stream may sound again
std::atomic<bool> g_objectsBusy{false};
// Under g_objectsBusy, as g_objectsLeft: Apple's Atmos stream of now may pass on another thread than the last.
detail::ObjectItems g_items(detail::ItemsOf::Apple, kObjects);
detail::ObjectItems g_tailItems(detail::ItemsOf::Tail, kObjects);  // the deck's Atmos thread only
const core_sing::StudioStream* g_itemsFor = nullptr;  // whose frames g_items counts
core_sing::LightFilter g_light;      // Apple's audio thread only
core_sing::LightFilter g_tailLight;  // the deck's audio thread only
// The studio stream Apple's last block went through; StartStudio sets it too, for the one it flushed itself.
std::atomic<const core_sing::StudioStream*> g_lastStudio{nullptr};
// Light mode ran on the last block: else its filter still holds a few ms of another moment, which it forgets first.
bool g_lightOn = false;              // Apple's audio thread only
bool g_tailLightOn = false;          // the deck's audio thread only
bool g_tailOn = false;               // the deck's audio thread only: its studio stream holds the old song
std::int64_t g_tailQuiet = 0;        // the deck's audio thread only: frames fed since the deck fell silent
// Counts the mixes' second players, started and stopped. One whose stream stopped before all it held was heard (a mix
// cancelled, a song that ended) leaves that in the deck's studio stream: the next mix must not play it.
std::atomic<std::uint32_t> g_tailMix{0};
std::uint32_t g_tailMixSeen = 0;     // the deck's audio thread only

// Light mode's voice gate (core_sing::SungSpans): whether someone sings in what Apple's stream and the deck's play now,
// as Sing's thread reads it from Apple's analysis; -1 while not known, and the voice is then taken out everywhere.
std::atomic<int> g_sung{-1};
std::atomic<int> g_tailSung{-1};
core_sing::GateRamp g_gate;      // Apple's audio thread only
core_sing::GateRamp g_tailGate;  // the deck's audio thread only
// AutoMix's voiceOut on with Sing off: the light filter runs on the deck's stream for the rest of the mix, so that it
// does not come and go (each start crossfades from the song as it is, a few ms earlier).
bool g_tailDucking = false;      // the deck's audio thread only

// Studio mode on and off (Sing's thread) and Apple's player paused and playing (the thread that sets its rate) both
// move Apple's clock: under one lock.
std::mutex g_transition;
bool g_holding = false;           // studio mode holds the sound back
const void* g_pausedOn = nullptr; // the song Apple's player paused on, only to compare

int RateIndex(int rate) {
    for (size_t i = 0; i < std::size(kRates); i++) {
        if (kRates[i] == rate) return static_cast<int>(i);
    }
    return -1;
}

const core_sing::ModelSpec& Spec() { return *core_sing::kModels[g_model.load(std::memory_order_relaxed)]; }

// The store's streams of the model being run.
Studios& Running(StudioStore& store) {
    return store.byModel[static_cast<size_t>(g_model.load(std::memory_order_relaxed))];
}

core_sing::StudioStream* StudioFor(StudioStore& store, int rate) {
    const int index = RateIndex(rate);
    return index < 0 ? nullptr : Running(store)[index].load(std::memory_order_acquire);
}

StudioStore& MainStore() { return g_inObjects.load(std::memory_order_relaxed) ? g_atmos : g_stereo; }

// The rate of the stream Apple's song plays in, 0 when there is none.
int MainRate() {
    return g_inObjects.load(std::memory_order_relaxed) ? g_objectsRate.load(std::memory_order_relaxed)
                                                       : detail::MainStreamRate();
}

core_sing::StudioStream* MainStudio() { return StudioFor(MainStore(), MainRate()); }

void FlushAll(std::initializer_list<StudioStore*> stores, Fade fade) {
    for (StudioStore* store : stores) {
        for (auto& slot : Running(*store)) {
            if (core_sing::StudioStream* studio = slot.load(std::memory_order_acquire)) studio->Flush(fade);
        }
    }
}
void FlushMain(Fade fade) { FlushAll({&g_stereo, &g_atmos}, fade); }

// Seconds the playing stream holds and nobody heard: what Apple's player must go back to stay on the sound.
double HeldNow() {
    core_sing::StudioStream* studio = MainStudio();
    return studio ? studio->Held() : 0;
}

// What Apple's clock is held back by: the playing stream's lag, the nominal delay before there is one.
double LagNow() {
    core_sing::StudioStream* studio = MainStudio();
    return studio ? studio->Lag() : Spec().delaySeconds;
}

// A block in studio mode with no stream for its rate yet: silent, as the stream will be for its delay anyway.
void Mute(float* samples, size_t count) { std::fill(samples, samples + count, 0.0f); }

bool Sounds(const float* samples, size_t count) {
    return std::any_of(samples, samples + count,
                       [](float sample) { return std::fabs(sample) > kSilentSample; });
}

// The studio stream for a block of Apple's, made to forget what it held of an older song when another one played
// meanwhile. Null: it is being built, and the block is silent.
core_sing::StudioStream* TakeOver(StudioStore& store, int rate) {
    core_sing::StudioStream* studio = StudioFor(store, rate);
    if (!studio) {
        store.wanted.store(rate, std::memory_order_relaxed);
    } else if (g_lastStudio.exchange(studio, std::memory_order_relaxed) != studio) {
        studio->Flush(Fade::None);
    }
    return studio;
}

// The stream another kind took over from, on a silent block of it: null once all it held was heard.
core_sing::StudioStream* StillHeld(Leftover& left, unsigned frames, int rate) {
    if (!left.studio || !detail::SingHoldsSound()) return left.studio = nullptr;
    left.quiet += frames;
    if (static_cast<double>(left.quiet) > left.studio->Lag() * rate) left.studio = nullptr;
    return left.studio;
}

// The main audio thread only: true when the local file player sounds again from another place, what `studio` held
// then dropped. Before the block is processed, so none of the new place is lost.
bool LocalPlayerMoved(core_sing::StudioStream& studio, const float* samples, unsigned frames) {
    if (!g_localMoved.load(std::memory_order_relaxed) || !Sounds(samples, size_t{frames} * 2)) return false;
    if (!g_localMoved.exchange(false, std::memory_order_relaxed)) return false;
    studio.Flush(Fade::None);
    g_paused.store(false, std::memory_order_relaxed);
    g_localMoveSeen.store(true, std::memory_order_relaxed);
    return true;
}

}  // namespace

namespace detail {

// The gate's depth for the next block from what Sing's thread last said (g_sung): not known (a new song, a seek, the
// switch of a mix near) puts the removal back at once, which the filter's own 50 ms slew keeps from clicking.
double GateDepth(core_sing::GateRamp& ramp, int sung, unsigned frames, int rate) {
    if (sung < 0) {
        ramp.Reset(1);
        return 1;
    }
    return ramp.Step(sung != 0, frames, rate);
}

void SingHearsObjects(std::uint64_t stream, int rate) {
    g_objectsRate.store(rate, std::memory_order_relaxed);
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (stream < g_objectsStream.load(std::memory_order_relaxed) &&
        now - g_objectsHeardAt.load(std::memory_order_relaxed) < kStreamLeft) return;
    g_objectsStream.store(stream, std::memory_order_relaxed);
    g_objectsHeardAt.store(now, std::memory_order_relaxed);
    g_inObjects.store(true, std::memory_order_relaxed);
}

void SingMain(float* samples, unsigned frames, int rate) {
    if (g_inObjects.load(std::memory_order_relaxed)) {
        if (!Sounds(samples, size_t{frames} * 2)) {  // silence beside the Dolby Atmos stream, which plays
            if (core_sing::StudioStream* studio = StillHeld(g_stereoLeft, frames, rate)) {
                studio->Process(samples, frames, g_voice.load(std::memory_order_relaxed),
                                g_paused.load(std::memory_order_relaxed), g_music.load(std::memory_order_relaxed),
                                LastPlayerVolume());
            }
            return;
        }
        g_inObjects.store(false, std::memory_order_relaxed);
    }
    const auto mode = static_cast<Mode>(g_mode.load(std::memory_order_relaxed));
    const int sung = g_sung.load(std::memory_order_relaxed);
    if (mode == Mode::Light && !g_lightOn) {
        g_light.Reset();
        g_gate.Reset(sung != 0 ? 1 : 0);
    }
    g_lightOn = mode == Mode::Light;
    if (mode == Mode::Off) return;
    const double voice = g_voice.load(std::memory_order_relaxed);
    const double music = g_music.load(std::memory_order_relaxed);
    if (mode == Mode::Light) {
        const double depth = GateDepth(g_gate, sung, frames, rate);
        g_light.Process(samples, frames, rate, core_sing::GatedVoice(voice, depth), music);
        return;
    }
    if (RateIndex(rate) < 0) return;  // a rate studio mode does not run at: the song as it is
    core_sing::StudioStream* studio = TakeOver(g_stereo, rate);
    if (!studio) return Mute(samples, size_t{frames} * 2);
    g_stereoLeft = {studio};
    bool paused = g_paused.load(std::memory_order_relaxed);
    if (paused && LocalPlayerMoved(*studio, samples, frames)) paused = false;
    // The player's volume as it changes is heard at once, not the delay later: the stream keeps the song without it.
    studio->Process(samples, frames, voice, paused, music, LastPlayerVolume());
}

namespace {

void ObjectsThrough(float* samples, unsigned frames, int rate, size_t width, void* const* items) {
    core_sing::StudioStream* studio = nullptr;
    if (g_inObjects.load(std::memory_order_relaxed)) {
        studio = TakeOver(g_atmos, rate);
        if (!studio) return Mute(samples, frames * width);
        g_objectsLeft = {studio};
    } else {
        studio = StillHeld(g_objectsLeft, frames, rate);  // the stereo stream plays
        if (!studio) return;
    }
    if (g_itemsFor != studio) g_items.Clear();
    g_itemsFor = studio;
    g_items.Read(items, width);
    studio->ProcessObjects(samples, width, frames, g_items.Sides(), g_voice.load(std::memory_order_relaxed),
                           g_paused.load(std::memory_order_relaxed), g_music.load(std::memory_order_relaxed));
    const core_sing::StudioStream::Place block = studio->LastBlock();
    g_items.Hold(block.taken);
    g_items.Give(items, width, block.heard);
}

}  // namespace

// Apple's player puts its volume on the objects after this, so what is held back takes the volume of now by itself.
void SingObjects(std::uint64_t stream, float* samples, unsigned frames, int rate, int channels, void* const* items) {
    if (!SingHoldsSound()) return;
    const auto width = static_cast<size_t>(channels);
    if (RateIndex(rate) < 0 || width > kObjects) return;
    if (stream != g_objectsStream.load(std::memory_order_relaxed)) return Mute(samples, frames * width);
    if (g_objectsBusy.exchange(true, std::memory_order_acquire)) return Mute(samples, frames * width);
    ObjectsThrough(samples, frames, rate, width, items);
    g_objectsBusy.store(false, std::memory_order_release);
}

namespace {

// The deck's block through its studio stream, the same lag as Apple's, so the mix stays in step as heard; after the
// deck falls silent, what that stream still holds. `process` runs the block through the stream.
template <typename Process>
bool StudioTail(StudioStore& store, float* samples, size_t count, unsigned frames, int rate, bool heard,
                Process process) {
    core_sing::StudioStream* studio = StudioFor(store, rate);
    if (!studio) {
        store.wanted.store(rate, std::memory_order_relaxed);
        if (heard) Mute(samples, count);
        return false;
    }
    if (!heard && !g_tailOn) return false;
    if (heard && !g_tailOn) {
        core_sing::StudioStream* main = MainStudio();
        studio->Flush(Fade::None, main ? main->Lag() : Spec().delaySeconds);
        g_tailOn = true;
    }
    if (heard) {
        g_tailQuiet = 0;
    } else {
        Mute(samples, count);
        g_tailQuiet += frames;
        if (static_cast<double>(g_tailQuiet) > studio->Lag() * rate) g_tailOn = false;  // all of it heard
    }
    process(*studio);
    return true;
}

// A mix's second player started or stopped since the last block: the next sound the deck gives starts a flushed stream.
void FollowTailMix() {
    const std::uint32_t mix = g_tailMix.load(std::memory_order_relaxed);
    if (mix == g_tailMixSeen) return;
    g_tailMixSeen = mix;
    g_tailOn = g_tailLightOn = g_tailDucking = false;
    g_tailQuiet = 0;
}

}  // namespace

// The deck's copy of the old song gets what Apple's stream gets.
bool SingTail(float* samples, unsigned frames, int rate, bool heard) {
    if (AutoMixTailChannels() != 2) return heard;  // a silent stream beside the deck's own, on another thread
    FollowTailMix();
    const auto mode = static_cast<Mode>(g_mode.load(std::memory_order_relaxed));
    if (mode != Mode::Studio) {
        g_tailOn = false;
        // The plan's voiceOut, for the block the deck just gave: with Sing off, the light filter alone turns A's
        // singer down from its start to the end of the mix.
        const float out = detail::AutoMixTailVoice();
        g_tailDucking = mode == Mode::Off && (g_tailDucking || out < 1.0f);
        const bool light = (mode == Mode::Light || g_tailDucking) && heard;
        const int sung = g_tailSung.load(std::memory_order_relaxed);
        if (light && !g_tailLightOn) {
            g_tailLight.Reset();
            g_tailGate.Reset(sung != 0 ? 1 : 0);
        }
        g_tailLightOn = light;
        if (!light) return heard;
        double voice = out;
        double music = 1;
        if (mode == Mode::Light) {
            const double depth = GateDepth(g_tailGate, sung, frames, rate);
            voice = std::min(core_sing::GatedVoice(g_voice.load(std::memory_order_relaxed), depth), voice);
            music = g_music.load(std::memory_order_relaxed);
        }
        g_tailLight.Process(samples, frames, rate, voice, music);
        return heard;
    }
    g_tailLightOn = false;  // so that the light filter starts afresh if Studio gives way within this mix
    if (RateIndex(rate) < 0) return heard;
    return StudioTail(g_stereoTail, samples, size_t{frames} * 2, frames, rate, heard,
                      [&](core_sing::StudioStream& studio) {
        studio.Process(samples, frames, g_voice.load(std::memory_order_relaxed), false,
                       g_music.load(std::memory_order_relaxed));
    });
}

// The places are the second player's own of now: it plays a song whose objects do not move, ahead of what is heard.
bool SingTailObjects(float* samples, unsigned frames, int rate, int channels, void* const* items, bool heard) {
    if (AutoMixTailChannels() != channels) return heard;  // as in SingTail
    FollowTailMix();
    const auto width = static_cast<size_t>(channels);
    if (!SingHoldsSound()) g_tailOn = false;
    if (!SingHoldsSound() || RateIndex(rate) < 0 || width > kObjects) return heard;
    g_tailItems.Read(items, width);
    return StudioTail(g_atmosTail, samples, frames * width, frames, rate, heard, [&](core_sing::StudioStream& studio) {
        studio.ProcessObjects(samples, width, frames, g_tailItems.Sides(), g_voice.load(std::memory_order_relaxed),
                              false, g_music.load(std::memory_order_relaxed));
    });
}

void SingSeeked() {
    g_sung.store(-1, std::memory_order_relaxed);  // the voice gate does not know the new place yet
    FlushMain(Fade::Held);
    std::lock_guard lock(g_transition);
    if (g_holding) HoldClockBack(Spec().delaySeconds);  // what a flushed stream lags by
}

// Paused, studio mode stops reading its stream and keeps what it holds, so playing again goes on from there at once.
void SingPaused() {
    const void* song = CurrentSong();  // Apple's player is called outside the lock
    std::lock_guard lock(g_transition);
    if (g_paused.exchange(true, std::memory_order_relaxed)) return;
    g_pausedOn = song;
}

// Called before Apple's player plays, which reads its time then. Another song meanwhile: what was held is dropped.
void SingPlays() {
    const void* song = CurrentSong();
    std::lock_guard lock(g_transition);
    if (!g_paused.load(std::memory_order_relaxed)) return;
    const bool sameSong = song == g_pausedOn;
    if (!sameSong) FlushMain(Fade::None);
    if (g_holding) HoldClockBack(sameSong ? LagNow() : Spec().delaySeconds);
    g_localMoved.store(false, std::memory_order_relaxed);  // the local file player is left
    g_paused.store(false, std::memory_order_relaxed);
}

// The local file player starts: after its own pause, with nothing moved since, it goes on from what studio mode held.
void SingLocalPlays() {
    std::lock_guard lock(g_transition);
    const bool sameSpot = g_paused.load(std::memory_order_relaxed) && g_pausedOn == &kLocalSong &&
                          !g_localMoved.load(std::memory_order_relaxed);
    if (!sameSpot) FlushMain(Fade::None);
    if (g_holding) HoldClockBack(sameSpot ? LagNow() : Spec().delaySeconds);
    g_localMoved.store(false, std::memory_order_relaxed);
    g_paused.store(false, std::memory_order_relaxed);
}

// Studio mode stops reading its stream as Apple's sound stops, and keeps what it holds until it knows why.
void SingLocalReset() {
    std::lock_guard lock(g_transition);
    g_localMoved.store(true, std::memory_order_relaxed);
    if (!g_paused.exchange(true, std::memory_order_relaxed)) g_pausedOn = &kLocalSong;
}

// The reset before it was a pause.
void SingLocalStopped() { g_localMoved.store(false, std::memory_order_relaxed); }

bool SingHoldsSound() { return g_mode.load(std::memory_order_relaxed) == static_cast<int>(Mode::Studio); }

double SingLag() {
    std::lock_guard lock(g_transition);
    return g_holding ? LagNow() : 0;
}

void SingTailNewMix() { g_tailMix.fetch_add(1, std::memory_order_relaxed); }

void SingTailDrop() { FlushAll({&g_stereoTail, &g_atmosTail}, Fade::Held); }

}  // namespace detail

namespace {

// The loaded model as the splitter runs it, telling whether a stream's step ran a window, and whether the model did:
// only windows it ran are timed.
struct WindowFlag final : core_sing::VocalModel {
    explicit WindowFlag(core_sing::VocalModel& inner) : VocalModel(inner.spec), model(inner) {}
    bool Run(const float* spectrum, float* vocals) override {
        ran = true;
        return worked = model.Run(spectrum, vocals);
    }
    core_sing::VocalModel& model;
    bool ran = false;
    bool worked = false;  // the last window
};

// What Sing's thread knows and tells the interface.
struct Studio {
    int index = -1;  // of core_sing::kModels, while a model is loaded
    std::unique_ptr<sing::OrtVocalModel> model;
    std::unique_ptr<WindowFlag> flag;  // around `model`, which the splitter runs through it
    std::unique_ptr<core_sing::VocalSplitter> splitter;
    std::atomic<bool> installing{false};    // ampify sing install runs
    std::atomic<bool> installEnded{false};  // it ended and nobody looked yet
    std::atomic<int> installCode{0};        // then its exit code: -1 when it could not start or was stopped
    std::uint64_t installSize = 0;          // bytes it downloads
    std::string installWhat;                // for that model, or that engine's part ("cuda", "tensorrt")
    bool installCountsCuda = false;         // an engine's download fetches CUDA's part too
    bool failed = false;
    std::string reason;
};

// A model loading on a thread of its own: TensorRT builds its engine for the card the first time, for minutes, and
// Sing's thread keeps following the interface meanwhile. A load for a wish that changed ends alone, its model dropped.
struct Loading {
    int index = 0;  // of core_sing::kModels
    audio::SingEngine engine = audio::SingEngine::DirectMl;
    std::atomic<bool> done{false};
    std::unique_ptr<sing::OrtVocalModel> model;  // null once done when it failed
    std::string why;
    double ms = 0;
};

constexpr std::string_view kDownloadFailed = "download failed";
constexpr std::string_view kTooSlow = "too slow on this computer";
constexpr std::string_view kOtherRate = "studio mode does not run at this output's sample rate";

std::filesystem::path SingFolder() { return KitDirectory() / L"sing"; }

std::filesystem::path CudaFolder() { return SingFolder() / std::string(sing_pack::kCudaFolder); }

std::string EngineName(audio::SingEngine engine) {
    switch (engine) {
        case audio::SingEngine::Cuda: return "CUDA";
        case audio::SingEngine::TensorRt: return "TensorRT";
        default: return "DirectML";
    }
}

const sing_pack::Model& PackModel(int index) { return *sing_pack::kModels[index]; }

// How much of a download of `total` bytes has come in, 0 to 1, from the files being written: those in place count
// whole (the runtime when only a model was fetched counts nothing, as it was not part of `total`).
double DownloadProgress(const sing_pack::Model& model, std::uint64_t total) {
    const std::filesystem::path downloads = KitDirectory() / L"downloads";
    std::uintmax_t have = 0;
    for (const sing_pack::Download* item : {&sing_pack::kRuntime, &model.download}) {
        std::error_code ec;
        std::filesystem::path part = downloads / std::string(item->name);
        part += ".part";
        if (auto size = std::filesystem::file_size(part, ec); !ec) have += size;
    }
    if (sing_pack::RuntimeReady(SingFolder()) && total > model.download.size) have += sing_pack::kRuntime.size;
    return total == 0 ? 0 : std::min(1.0, static_cast<double>(have) / static_cast<double>(total));
}

// The same for an engine's part: each of its files in place counts its whole span, each one coming in what it holds.
double EngineProgress(bool tensorRt, bool countsCuda, std::uint64_t total) {
    const std::filesystem::path downloads = KitDirectory() / L"downloads";
    const std::filesystem::path cuda = CudaFolder();
    std::uint64_t have = 0;
    const auto count = [&](const sing_pack::Entry& entry) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(cuda / std::string(entry.name), ec)) {
            have += entry.span;
            return;
        }
        const std::uintmax_t size = std::filesystem::file_size(downloads / (std::string(entry.name) + ".part"), ec);
        if (!ec) have += std::min<std::uint64_t>(size, entry.span);
    };
    if (countsCuda) std::ranges::for_each(sing_pack::kCudaEntries, count);
    if (tensorRt) {
        std::ranges::for_each(sing_pack::kTensorRtEntries, count);
        std::ranges::for_each(sing_pack::kBuilderResources, count);
    }
    return total == 0 ? 0 : std::min(1.0, static_cast<double>(have) / static_cast<double>(total));
}

struct SingWish {
    Mode mode = Mode::Off;
    double voice = 1;
    int model = 0;  // index of core_sing::kModels
    double music = 1;
    audio::SingEngine engine = audio::SingEngine::Auto;
};

// What the interface asked last, through the shared block; off when there is none.
SingWish ReadWish() {
    audio::SingRequest request;
    audio::SharedAudio* block = SharedAudioBlock();
    if (!block || !audio::ReadSingRequest(*block, request)) return {};
    return {static_cast<Mode>(request.mode), request.voice, request.model == audio::SingModel::Precise ? 1 : 0,
            request.music, request.engine};
}

audio::SingReason ReasonCode(const std::string& reason) {
    if (reason.empty()) return audio::SingReason::None;
    if (reason == "dolby atmos") return audio::SingReason::DolbyAtmos;
    if (reason == kDownloadFailed) return audio::SingReason::DownloadFailed;
    if (reason == kTooSlow) return audio::SingReason::TooSlow;
    if (reason == kOtherRate) return audio::SingReason::SampleRate;
    if (reason.find("graphics card") != std::string::npos) return audio::SingReason::NoGraphicsCard;
    return audio::SingReason::ModelFailed;
}

// Apple's stores as its assets number them (StorefrontID) and as its web API names them, the same table as the automix
// extension's; another store is asked in "us".
std::string StoreCode(const std::string& number) {
    static constexpr std::pair<std::string_view, std::string_view> kStores[] = {
        {"143441", "us"}, {"143442", "fr"}, {"143443", "de"}, {"143444", "gb"}, {"143445", "at"}, {"143446", "be"},
        {"143447", "fi"}, {"143448", "gr"}, {"143449", "ie"}, {"143450", "it"}, {"143451", "lu"}, {"143452", "nl"},
        {"143453", "pt"}, {"143454", "es"}, {"143455", "ca"}, {"143456", "se"}, {"143457", "no"}, {"143458", "dk"},
        {"143459", "ch"}, {"143460", "au"}, {"143461", "nz"}, {"143462", "jp"}, {"143463", "hk"}, {"143464", "sg"},
        {"143465", "cn"}, {"143466", "kr"}, {"143467", "in"}, {"143468", "mx"}, {"143469", "ru"}, {"143470", "tw"},
        {"143478", "pl"}, {"143480", "tr"}, {"143503", "br"}, {"143505", "ar"}};
    for (const auto& [store, code] : kStores) {
        if (store == number) return std::string(code);
    }
    return "us";
}

// Apple's clock runs about 150 ms behind the samples it writes (knowledge/apple-music-playback.md) and the gate is
// looked at every tenth of a second or a little more: it reads the song that far ahead, with 0.1 s to spare, so that
// it opens before the voice, never after.
constexpr double kGateLead = 0.35;
constexpr double kTailGateLead = 0.2;  // the deck says the time of what it just sent: the tick and the spare alone
// Apple's player leaves a song (its end, or the switch of a mix) before Sing's thread sees the next one: the removal
// is back on this long before, so that the next song cannot start on its voice.
constexpr double kEndGuard = 0.3;
constexpr double kBackJump = 0.5;  // seconds: Apple's clock may step back a little by itself
const wchar_t* const kGateOffFile = L"sing-gate.off";  // in the kit: the gate stays out, to compare by ear

// Apple's analysis of one song, fetched on a thread of its own: the web API answers in a second or ten.
struct GateFetch {
    std::string catalogId;
    std::string store;
    std::atomic<bool> done{false};
    std::vector<core_sing::SungSpan> spans;
    std::string why;  // why there are none
};

// Light mode's voice gate, on Sing's thread: the song Apple plays and its sung spans (g_sung), and the spans of the song
// AutoMix mixes out, which the deck plays on (g_tailSung).
class VoiceGate {
public:
    void Follow(bool on) {
        if (!on) {
            if (m_item) Forget();
            return;
        }
        detail::SongNow now;
        if (!detail::SongPlayingNow(now, false)) {
            g_sung.store(-1, std::memory_order_relaxed);
            g_tailSung.store(-1, std::memory_order_relaxed);
            return;
        }
        // The address alone is not enough: Apple may give the next song the one it just freed. Time going back tells it
        // too, or a jump back in the same song, which its catalog id then says.
        const bool back = now.time + kBackJump < m_time;
        if (now.item != m_item || back) {
            detail::SongNow who;
            if (!detail::SongPlayingNow(who, true) || who.item != now.item) {  // moved on again: next pass
                g_sung.store(-1, std::memory_order_relaxed);
                g_tailSung.store(-1, std::memory_order_relaxed);
                return;
            }
            if (now.item != m_item || who.catalogId != m_playing) NewSong(who);
        }
        m_time = now.time;
        TakeFetch();
        const auto state = [](const std::vector<core_sing::SungSpan>& spans, double at) {
            return spans.empty() || at < 0 ? -1 : core_sing::SungAt(spans, at) ? 1 : 0;
        };
        const double ahead = now.time + kGateLead;
        const bool leaving = now.end > 0 && ahead >= now.end - kEndGuard;
        g_sung.store(leaving ? -1 : state(m_spans, ahead), std::memory_order_relaxed);
        const double tail = detail::AutoMixTailTime();
        g_tailSung.store(state(m_outSpans, tail < 0 ? tail : tail + kTailGateLead), std::memory_order_relaxed);
    }

private:
    void Forget() {
        m_item = nullptr;
        m_playing.clear();
        m_time = 0;
        m_catalogId.clear();
        m_spans.clear();
        m_outSpans.clear();
        g_sung.store(-1, std::memory_order_relaxed);
        g_tailSung.store(-1, std::memory_order_relaxed);
    }

    void NewSong(const detail::SongNow& who) {
        // The song AutoMix mixes out leaves Apple's player as the next one comes in: the deck plays its end on.
        m_outSpans = detail::AutoMixOpen() ? std::move(m_spans) : std::vector<core_sing::SungSpan>{};
        m_spans.clear();
        m_item = who.item;
        m_playing = who.catalogId;
        m_catalogId = who.catalogId;
        m_store = StoreCode(who.storefront);
        std::error_code error;
        if (std::filesystem::exists(KitDirectory() / kGateOffFile, error)) {
            Note("Sing: the voice gate is off (sing-gate.off), the voice is taken out everywhere");
            m_catalogId.clear();
            return;
        }
        if (m_catalogId.empty() || m_catalogId == "0") {
            Note("Sing: a song outside Apple's catalog has no voice analysis, the voice is taken out everywhere");
            m_catalogId.clear();
            return;
        }
        if (!m_fetch) StartFetch();  // else once the one under way ends (TakeFetch)
    }

    void StartFetch() {
        auto job = std::make_shared<GateFetch>();
        job->catalogId = m_catalogId;
        job->store = m_store;
        m_fetch = job;
        std::thread([job] {
            const appleweb::Fetch fetch{
                [](const std::string& url) { return win::SendHttps(L"GET", url, {}, {}); },
                [](const std::string& url, const HttpHeaders& headers) {
                    return win::SendHttps(L"GET", url, {}, headers);
                }};
            const std::vector<std::string> ids = appleweb::CatalogIds({job->catalogId});
            const HttpResponse answer = appleweb::Analysis(fetch, appleweb::Storefront(job->store), ids);
            const std::optional<Json> json = answer.status == 200 ? Json::Parse(answer.text) : std::nullopt;
            const Json* items = json ? json->Find("items") : nullptr;
            const Json* song = items ? items->Find(job->catalogId) : nullptr;
            if (song) job->spans = core_sing::SungSpans(*song);
            job->why = answer.status != 200 ? answer.text
                       : !song              ? "Apple has not analysed it"
                       : job->spans.empty() ? "no part of it is sung"
                                            : "";
            job->done.store(true, std::memory_order_release);
        }).detach();
    }

    void TakeFetch() {
        if (!m_fetch || !m_fetch->done.load(std::memory_order_acquire)) return;
        const std::shared_ptr<GateFetch> job = std::move(m_fetch);
        m_fetch.reset();
        if (job->catalogId != m_catalogId) {  // the song changed meanwhile
            if (!m_catalogId.empty()) StartFetch();
            return;
        }
        m_spans = job->spans;
        Note(m_spans.empty() ? "Sing: no voice analysis for this song (" + job->why + "), the voice is taken out everywhere"
                             : "Sing: the voice is taken out only where Apple's analysis hears a singer (" +
                                   std::to_string(m_spans.size()) + " part(s))");
    }

    const void* m_item = nullptr;
    std::string m_playing;  // the catalog id Apple gives for it
    double m_time = 0;      // where it was at the last look, in seconds
    std::string m_catalogId;  // empty: nothing to fetch for this song
    std::string m_store;
    std::vector<core_sing::SungSpan> m_spans;     // of m_item, empty while not known
    std::vector<core_sing::SungSpan> m_outSpans;  // of the song AutoMix mixes out
    std::shared_ptr<GateFetch> m_fetch;           // the one fetch under way, or done and not taken yet
};

// The stream an audio thread asked for, made here for the model being run.
void Build(StudioStore& store) {
    const int rate = store.wanted.exchange(0, std::memory_order_relaxed);
    const int index = RateIndex(rate);
    if (index < 0 || Running(store)[index].load(std::memory_order_acquire)) return;
    // Kept for the process's life: an audio thread may hold it at any time.
    Running(store)[index].store(new core_sing::StudioStream(rate, Spec(), store.objects), std::memory_order_release);
}

class SingThread {
public:
    void Run() {
        auto nextRequest = std::chrono::steady_clock::now();
        for (;;) {
            if (std::chrono::steady_clock::now() >= nextRequest) {
                Follow();
                nextRequest = std::chrono::steady_clock::now() + kRequestEvery;
            }
            if (m_studioOn) {
                for (StudioStore* store : kStores) Build(*store);
            }
            if (!RunModel()) std::this_thread::sleep_for(m_studioOn ? kTick : kRequestEvery);
        }
    }

private:
    Studio m_studio;
    VoiceGate m_voiceGate;
    bool m_studioOn = false;
    Mode m_reported = Mode::Off;
    Mode m_wished = Mode::Off;
    int m_wishedModel = 0;
    audio::SingEngine m_wishedEngine = audio::SingEngine::Auto;
    audio::SingEngine m_engine = audio::SingEngine::Auto;  // running the loaded model
    core_sing::EngineFailures m_engineFailed;              // passed over until asked again
    audio::SingEngineNote m_engineNote = audio::SingEngineNote::None;
    std::shared_ptr<Loading> m_loading;
    std::vector<std::shared_ptr<Loading>> m_setAside;  // loads for a wish that changed, until they end
    std::chrono::steady_clock::time_point m_restingSince{};  // studio mode last asked for, or the model loaded
    core_sing::PaceWatch m_pace{core_sing::kStandard.RunBudget()};  // the loaded model's windows, timed
    core_sing::FailureWatch m_failures;                      // and whether they ran
    std::uint64_t m_missesNoted = 0;                         // the playing stream's misses already in the journal
    std::chrono::steady_clock::time_point m_missNotedAt{};

    // The interface's request, applied: the voice at once, the mode once what it needs is there.
    void Follow() {
        const SingWish wish = ReadWish();
        g_voice.store(static_cast<float>(wish.voice), std::memory_order_relaxed);
        g_music.store(static_cast<float>(wish.music), std::memory_order_relaxed);
        if (g_localMoveSeen.exchange(false, std::memory_order_relaxed)) {
            Note("Sing: Apple's local file player moved, studio mode starts again from there");
        }
        if (wish.mode == Mode::Studio && m_wished != Mode::Studio) {
            // Asked again, whatever failed is tried again: a download, a card busy or full of a game at the time.
            m_studio.failed = false;
            m_studio.reason.clear();
            m_engineFailed = {};
        }
        if (wish.model != m_wishedModel) SwitchModel(wish.model);
        if (wish.engine != m_wishedEngine) SwitchEngine(wish.engine);
        m_wished = wish.mode;
        Mode effective = wish.mode;
        std::string reason;
        if (wish.mode == Mode::Studio && !StudioUsable(reason)) effective = reason.empty() ? Mode::Off : Mode::Light;
        // Light asked for because Studio was too slow here (the extension's automatic quality): it still says why.
        if (wish.mode == Mode::Light && m_studio.failed && m_studio.reason == kTooSlow) reason = m_studio.reason;
        if (effective != Mode::Studio && m_studioOn) StopStudio();
        if (effective == Mode::Studio && !m_studioOn) StartStudio();
        // Light mode needs the stereo image; studio mode leaves the songs as they are. After StopStudio: its jump lands
        // on the stereo version.
        detail::WantStereo(wish.mode == Mode::Light || (wish.mode == Mode::Studio && effective == Mode::Light));
        if (effective != Mode::Studio) g_mode.store(static_cast<int>(effective), std::memory_order_relaxed);
        if (effective != m_reported) Note("Sing: " + ModeName(effective) + (reason.empty() ? "" : " (" + reason + ")"));
        m_reported = effective;
        m_voiceGate.Follow(effective == Mode::Light);
        RestModel(wish.mode == Mode::Studio);
        NoteMisses();
        PublishState(wish, effective, reason);
    }

    // Blocks played with the voice because the model ran late, in the journal at most every 10 s: what tells a busy
    // computer from a voice the model does not recognise.
    void NoteMisses() {
        core_sing::StudioStream* studio = m_studioOn ? MainStudio() : nullptr;
        const auto now = std::chrono::steady_clock::now();
        if (!studio || now - m_missNotedAt < 10s) return;
        const std::uint64_t misses = studio->Misses();
        if (misses < m_missesNoted) m_missesNoted = 0;  // another stream
        if (misses == m_missesNoted) return;
        Note("Sing: the model ran late, " + std::to_string(misses - m_missesNoted) +
             " block(s) played with the voice");
        m_missesNoted = misses;
        m_missNotedAt = now;
    }

    // Another model asked for: studio mode stops (back to Apple's own time), the old model leaves the graphics card at
    // once, and whatever failed with it is forgotten; the next Follow prepares the new one.
    void SwitchModel(int model) {
        Forget();
        m_wishedModel = model;
        g_model.store(model, std::memory_order_relaxed);  // studio mode is off: no audio thread reads the streams
    }

    // Another engine asked for: the model is loaded again with it, the same way.
    void SwitchEngine(audio::SingEngine engine) {
        Forget();
        m_wishedEngine = engine;
    }

    void Forget() {
        if (m_studioOn) StopStudio();
        UnloadModel();
        m_studio.failed = false;
        m_studio.reason.clear();
        m_engineFailed = {};
        m_engineNote = audio::SingEngineNote::None;
    }

    void UnloadModel() {
        m_studio.splitter.reset();
        m_studio.flag.reset();
        m_studio.model.reset();
        m_studio.index = -1;
        m_engine = audio::SingEngine::Auto;
        for (StudioStore* store : kStores) {
            for (Studios& studios : store->byModel) {
                for (auto& slot : studios) {
                    if (core_sing::StudioStream* studio = slot.load(std::memory_order_acquire)) studio->Rest();
                }
            }
        }
    }

    // The model, its graphics card memory and the streams' spectra go once studio mode was not asked for a while.
    // A load that ended after studio mode was left goes the same way.
    void RestModel(bool asked) {
        DropEndedLoads();
        const auto now = std::chrono::steady_clock::now();
        if (asked || (!m_studio.model && !m_loading)) {
            m_restingSince = now;
            return;
        }
        if (now - m_restingSince < kModelRests) return;
        if (m_loading && m_loading->done.load(std::memory_order_acquire)) m_loading.reset();
        if (!m_studio.model) return;
        UnloadModel();
        Note("Sing: the voice model left the graphics card, studio mode unused for a while");
    }

    // Whether studio mode can run now; while it cannot, `reason` says why, or stays empty while it is being prepared
    // (the sound is then left alone rather than switched to light mode a while).
    bool StudioUsable(std::string& reason) {
        if (detail::AppleSpatialObjects() > static_cast<int>(kObjects)) {  // never seen
            reason = "dolby atmos";
            return false;
        }
        if (m_studio.failed) {
            reason = m_studio.reason;
            return false;
        }
        if (m_studio.model) return RateFits(reason);
        const sing_pack::Model& pack = PackModel(m_wishedModel);
        if (!sing_pack::Ready(SingFolder(), pack)) {
            if (Install(std::string(pack.id), sing_pack::DownloadSize(SingFolder(), pack))) {
                m_studio.failed = true;
                m_studio.reason = std::string(kDownloadFailed);
            }
            reason = m_studio.reason;
            return false;
        }
        InstallSeen(pack.id);
        const core_sing::EnginePlan plan = PlanEngine();
        if (plan.fetch != audio::SingEngine::Auto) {
            FetchEngine(plan.fetch == audio::SingEngine::TensorRt);
            return false;  // planned again at the next look: in place by then, or passed over
        }
        if (plan.run == audio::SingEngine::Cuda) InstallSeen("cuda");
        if (plan.run == audio::SingEngine::TensorRt) InstallSeen("tensorrt");
        const bool loaded = Loaded(plan.run);
        reason = m_studio.failed ? m_studio.reason : "";
        return loaded && RateFits(reason);
    }

    // No stream yet (0) is fine: the first one is held from its first block. On another rate (a headset in a call, at
    // 16 kHz) light mode plays, until the output is back at one studio mode takes.
    static bool RateFits(std::string& reason) {
        const int rate = MainRate();
        if (rate == 0 || RateIndex(rate) >= 0) return true;
        reason = std::string(kOtherRate);
        return false;
    }

    // The engine that runs the model now, and the part to download first. Auto takes TensorRT only for a model whose
    // engine it built already: building one takes minutes, and is left to TensorRT chosen by name.
    core_sing::EnginePlan PlanEngine() const {
        const std::filesystem::path cuda = CudaFolder();
        const bool nvidia = HasNvidiaCard();
        const bool cudaReady = nvidia && sing_pack::CudaReady(cuda);
        bool tensorRt = cudaReady && sing_pack::TensorRtReady(cuda);
        if (tensorRt && m_wishedEngine == audio::SingEngine::Auto) {
            tensorRt = sing::OrtVocalModel::TensorRtBuilt(SingFolder(), *core_sing::kModels[m_wishedModel]);
        }
        return core_sing::PlanEngine(m_wishedEngine, {nvidia, cudaReady, tensorRt}, m_engineFailed);
    }

    // Starts ampify sing install `what` unless an install runs; true once one for `what` ended without what it
    // fetches, which the caller takes as a failed download.
    bool Install(const std::string& what, std::uint64_t size) {
        if (m_studio.installing.load()) return false;
        if (m_studio.installEnded.exchange(false) && m_studio.installWhat == what) {
            Note("Sing: ampify sing install " + what + " failed (code " + std::to_string(m_studio.installCode.load()) +
                 ")");
            return true;
        }
        m_studio.installing = true;
        m_studio.installSize = size;
        m_studio.installWhat = what;
        Note("Sing: downloading the studio files of " + what + " (" + std::to_string(size / 1000000) + " MB)");
        RunAmpifyInBackground({"sing", "install", what, "--kit-dir", ToUtf8(KitDirectory().wstring())},
                              [this](int code) {
            m_studio.installCode = code;
            m_studio.installEnded = true;  // before `installing` goes: Install reads them the other way round
            m_studio.installing = false;
        });
        return false;
    }

    // What an install fetched is in place: how it ended is no news any more, and an install of it later starts afresh
    // rather than reading that end as its own.
    void InstallSeen(std::string_view what) {
        if (!m_studio.installing.load() && m_studio.installWhat == what) m_studio.installEnded = false;
    }

    // An engine asked by name downloads its part first; a failed download passes it over until asked again.
    void FetchEngine(bool tensorRt) {
        const std::filesystem::path cuda = CudaFolder();
        if (!m_studio.installing.load()) m_studio.installCountsCuda = !sing_pack::CudaReady(cuda);
        if (!Install(tensorRt ? "tensorrt" : "cuda", sing_pack::EngineDownloadSize(cuda, tensorRt))) return;
        (tensorRt ? m_engineFailed.tensorRt : m_engineFailed.cuda) = true;
        m_engineNote = audio::SingEngineNote::DownloadFailed;
        Note(std::string("Sing: ") + (tensorRt ? "TensorRT" : "CUDA") + " could not be downloaded, another engine instead");
    }

    // Whether the model is loaded with `engine`: starts loading it, or takes what the loading thread made. A load for
    // another wish is set aside, and taken back if that wish comes again before it ends: two TensorRT builds of a
    // model would write the same cache, and hold the card twice.
    bool Loaded(audio::SingEngine engine) {
        if (m_loading && (m_loading->index != m_wishedModel || m_loading->engine != engine)) {
            m_setAside.push_back(std::move(m_loading));
            m_loading.reset();
        }
        if (!m_loading) {
            auto same = std::find_if(m_setAside.begin(), m_setAside.end(), [&](const std::shared_ptr<Loading>& job) {
                return job->index == m_wishedModel && job->engine == engine;
            });
            if (same == m_setAside.end()) {
                StartLoad(engine);
                return false;
            }
            m_loading = std::move(*same);
            m_setAside.erase(same);
        }
        DropEndedLoads();  // after the look above: a load that ended for the wish asked again is taken, not dropped
        if (!m_loading->done.load(std::memory_order_acquire)) return false;
        const std::shared_ptr<Loading> job = std::move(m_loading);
        m_loading.reset();
        if (!job->model) {
            LoadFailed(*job);
            return false;
        }
        UseModel(*job);
        return true;
    }

    // The loads set aside that ended: their model leaves the graphics card.
    void DropEndedLoads() {
        std::erase_if(m_setAside, [](const std::shared_ptr<Loading>& job) {
            return job->done.load(std::memory_order_acquire);
        });
    }

    void StartLoad(audio::SingEngine engine) {
        auto job = std::make_shared<Loading>();
        job->index = m_wishedModel;
        job->engine = engine;
        m_loading = job;
        const core_sing::ModelSpec& spec = *core_sing::kModels[job->index];
        if (engine == audio::SingEngine::TensorRt && !sing::OrtVocalModel::TensorRtBuilt(SingFolder(), spec)) {
            Note("Sing: TensorRT builds the " + std::string(spec.id) + " model's engine for this graphics card, "
                 "which takes minutes the first time");
        }
        std::thread([job, folder = SingFolder()] {
            const auto started = std::chrono::steady_clock::now();
            const core_sing::ModelSpec& model = *core_sing::kModels[job->index];
            job->model = sing::OrtVocalModel::Load(folder, model, PackModel(job->index).file, job->engine, job->why);
            job->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            job->done.store(true, std::memory_order_release);
        }).detach();
    }

    // DirectML failing leaves studio mode unavailable, as before NVIDIA's engines; one of these gives way to the next.
    void LoadFailed(const Loading& job) {
        const std::string id(core_sing::kModels[job.index]->id);
        if (job.engine == audio::SingEngine::DirectMl) {
            m_studio.failed = true;
            m_studio.reason = job.why;
            Note("Sing: studio mode unavailable: " + job.why);
            return;
        }
        (job.engine == audio::SingEngine::TensorRt ? m_engineFailed.tensorRt : m_engineFailed.cuda) = true;
        m_engineNote = audio::SingEngineNote::LoadFailed;
        Note("Sing: " + EngineName(job.engine) + " could not run the " + id + " model, another engine instead: " +
             job.why);
    }

    void UseModel(Loading& job) {
        const core_sing::ModelSpec& spec = *core_sing::kModels[job.index];
        m_studio.model = std::move(job.model);
        m_studio.flag = std::make_unique<WindowFlag>(*m_studio.model);
        m_studio.splitter = std::make_unique<core_sing::VocalSplitter>(*m_studio.flag);
        m_pace = core_sing::PaceWatch(spec.RunBudget());
        m_failures = {};
        m_studio.index = job.index;
        m_engine = job.engine;
        if (job.engine == m_wishedEngine) m_engineNote = audio::SingEngineNote::None;
        Note("Sing: the " + std::string(spec.id) + " voice model is loaded and run once with " + EngineName(job.engine) +
             " in " + Fixed(job.ms, 0) + " ms");
    }

    // Holds the sound back from now: the stream starts again silent for the delay, Apple's player is told it is that
    // much earlier and jumps to where it is, so that it reads its time again: one short pause, then all in step. With
    // no stream yet (nothing played since the start), the first one is held from its first block, with no jump.
    void StartStudio() {
        StudioStore& store = MainStore();
        const int rate = MainRate();
        store.wanted.store(rate, std::memory_order_relaxed);
        Build(store);
        core_sing::StudioStream* studio = StudioFor(store, rate);
        bool jump = false;
        {
            std::lock_guard lock(g_transition);
            if (studio) studio->Flush(Fade::Live);  // it was not playing: what it holds is old
            g_lastStudio.store(studio, std::memory_order_relaxed);  // any other stream met is flushed
            g_holding = true;
            g_mode.store(static_cast<int>(Mode::Studio), std::memory_order_relaxed);
            if (!g_paused.load()) {  // paused, the clock is held back when the player plays (SingPlays)
                detail::HoldClockBack(Spec().delaySeconds);
                jump = studio != nullptr;
            }
        }
        if (jump) detail::JumpInPlace(0);
        m_pace.Clear();
        m_studioOn = true;
    }

    // Back to Apple's own time: the player goes back by what was held and not heard, so nothing is skipped.
    void StopStudio() {
        double back = 0;
        {
            std::lock_guard lock(g_transition);
            back = g_holding ? HeldNow() : 0;
            g_holding = false;
            g_mode.store(static_cast<int>(Mode::Off), std::memory_order_relaxed);
            detail::HoldClockBack(0);
        }
        m_studioOn = false;
        detail::JumpInPlace(back);
    }

    // One step of every stream with work waiting, Apple's first; false when none had any.
    bool RunModel() {
        if (!m_studioOn || !m_studio.splitter) return false;
        bool worked = false;
        using Verdict = core_sing::FailureWatch::Verdict;
        Verdict verdict = Verdict::Runs;
        for (StudioStore* store : kStores) {
            for (auto& slot : Running(*store)) {
                core_sing::StudioStream* studio = slot.load(std::memory_order_acquire);
                if (!studio) continue;
                m_studio.flag->ran = false;
                const auto started = std::chrono::steady_clock::now();
                if (studio->Work(*m_studio.splitter)) worked = true;
                if (!m_studio.flag->ran) continue;
                if (const Verdict now = m_failures.Add(m_studio.flag->worked); now != Verdict::Runs) verdict = now;
                if (m_studio.flag->worked) {
                    // The objects' voices come later than the stereo one: the window has that much less time.
                    const double late = static_cast<double>(store->objects > 0 ? core_sing::ObjectVoice::kLatency : 0) /
                                        kRates[&slot - Running(*store).data()];
                    m_pace.Add(late + std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
                }
            }
        }
        if (m_pace.TooSlow()) GiveUpStudio();
        if (verdict != Verdict::Runs) ModelStopped(verdict == Verdict::LoadAgain);
        return worked;
    }

    // Every window fails now: the next Follow stops studio mode and loads the model again, or, when it never ran one,
    // goes on as after a load that failed.
    void ModelStopped(bool again) {
        Loading job;
        job.index = m_studio.index;
        job.engine = m_engine;
        job.why = m_studio.model->LastError();
        UnloadModel();
        if (!again) return LoadFailed(job);
        Note("Sing: the " + std::string(core_sing::kModels[job.index]->id) + " model stopped running with " +
             EngineName(job.engine) + ", loaded again: " + job.why);
    }

    // The card cannot run the model within its budget: rather than the voice coming back every hop, light mode
    // plays (the next Follow stops studio mode, going back by what was held) and the interface says why.
    void GiveUpStudio() {
        m_studio.failed = true;
        m_studio.reason = std::string(kTooSlow);
        Note("Sing: the " + std::string(Spec().id) + " model took more than " + Fixed(m_pace.Budget() * 1000, 0) +
             " ms for most of its last " + std::to_string(core_sing::PaceWatch::kWindows) +
             " windows: studio mode is too slow on this computer, light mode instead");
        m_pace.Clear();
    }

    void PublishState(const SingWish& wish, Mode effective, const std::string& reason) {
        audio::SharedAudio* block = SharedAudioBlock();
        if (!block) return;
        audio::SingStatus status;
        status.mode = static_cast<audio::SingMode>(effective);
        status.reason = ReasonCode(reason);
        status.studio = m_studio.model ? audio::SingStudio::Yes
                        : m_studio.failed && status.reason != audio::SingReason::DownloadFailed ? audio::SingStudio::No
                                                                                                 : audio::SingStudio::Unknown;
        core_sing::StudioStream* studio = m_studioOn ? MainStudio() : nullptr;
        if (m_studioOn) {
            status.phase = !studio || studio->Buffering() ? audio::SingPhase::Buffering : audio::SingPhase::On;
            status.delaySeconds = studio ? studio->Delay() : Spec().delaySeconds;
        } else if (wish.mode == Mode::Studio && m_studio.failed) {
            status.phase = audio::SingPhase::Failed;
        } else if (wish.mode == Mode::Studio && m_studio.installing.load()) {
            status.phase = audio::SingPhase::Downloading;
            const sing_pack::Model* model = sing_pack::FindModel(m_studio.installWhat);
            status.progress = model ? DownloadProgress(*model, m_studio.installSize)
                                    : EngineProgress(m_studio.installWhat == "tensorrt", m_studio.installCountsCuda,
                                                     m_studio.installSize);
        } else if (wish.mode == Mode::Studio && reason.empty()) {
            status.phase = audio::SingPhase::Loading;
        } else {
            status.phase = effective == Mode::Off ? audio::SingPhase::Off : audio::SingPhase::On;
        }
        // Light standing in for Studio (too slow here, another sample rate) leaves the loaded model at rest.
        const bool runs = m_studio.model && (effective == Mode::Studio || reason.empty());
        status.engine = runs ? m_engine : audio::SingEngine::Auto;
        status.windowMs = runs ? m_pace.Average() * 1000 : 0;
        status.engineNote = m_engineNote;
        audio::WriteSingStatus(*block, status);
    }

    static std::string ModeName(Mode mode) {
        return mode == Mode::Studio ? "studio mode" : mode == Mode::Light ? "light mode" : "off";
    }
};

}  // namespace

namespace detail {

void StartSing() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {
            // The model runs here: above the interface's work, below the audio thread's.
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            // Never destroyed: by the time a static destructor runs at exit, Windows has ended ONNX Runtime's and
            // DirectML's threads, and releasing the model's session then crashed AMPLibraryAgent.exe in onnxruntime.dll.
            auto* thread = new SingThread();
            thread->Run();
        }).detach();
    });
}

}  // namespace detail

}  // namespace ampify::win::audio_hooks
