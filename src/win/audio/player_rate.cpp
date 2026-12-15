// The speed of Apple's player (Ampify.player.setRate). Apple Music plays and pauses its player through
// AVCFPlayerSetRate, at 1 and 0 only (knowledge/apple-music-playback.md). AutoMix's hook on that function
// (automix.cpp) is the only one an import entry can hold, so it asks SpeedFor what to pass on: a pause unchanged, a 1
// turned into the speed asked for, so the speed holds across pauses, seeks and songs. The speed is set at once on the
// player that plays. Other players (AutoMix's second one) keep their own rates.
//
// That speed only moves Apple's clock: its player sends its sound at the normal speed whatever it is told (measured
// 15/12/2026). Ampify plays the stereo stream at the speed itself (audio_hooks.cpp, src/core/audio/stream_speed.hpp).

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>

#include <windows.h>

#include "../../core/audio/stream_speed.hpp"
#include "audio_hooks.hpp"
#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks {

namespace {

using SetRate_t = void(__cdecl*)(void* player, float rate);
using GetRate_t = float(__cdecl*)(void* player);

constexpr double kSlowest = 0.5;
constexpr double kFastest = 2.0;

std::atomic<float> g_speed{1.0f};
std::atomic<bool> g_pitchFollows{false};
std::atomic<bool> g_playStarts{false};  // Apple's player was told to play (KeepClockMoving)

constexpr auto kClockSettles = std::chrono::milliseconds(2500);  // after a start, before the rate is moved
constexpr auto kClockNudge = std::chrono::milliseconds(300);     // how long it stays moved
constexpr float kNudgeFactor = 1.02f;

// One StreamSpeed per sample rate and buffer size, made when a stream needs it and never freed: the audio thread of a
// stream on its way out may still be in it. The audio threads use it one at a time (g_speedUse).
constexpr size_t kSpeedSlots = 8;
std::mutex g_speedMake;
std::array<std::unique_ptr<audio::StreamSpeed>, kSpeedSlots> g_speeds;  // under g_speedMake
std::atomic<audio::StreamSpeed*> g_streamSpeed{nullptr};                // the stream Ampify follows now
std::atomic<bool> g_streamSpeedFresh{false};  // that stream is new: nothing of the one before is played
std::mutex g_speedUse;

// Apple's own functions, called directly: the hooks are not on Ampify's calls. Looked up at each change of speed
// (rare), so that a module loaded late is found.
struct RateApi {
    SetRate_t setRate = nullptr;
    GetRate_t getRate = nullptr;
    void (*release)(const void*) = nullptr;
};

RateApi Api() {
    RateApi found;
    if (HMODULE av = GetModuleHandleW(L"AVFoundationCF.dll")) {
        found.setRate = reinterpret_cast<SetRate_t>(GetProcAddress(av, "AVCFPlayerSetRate"));
        found.getRate = reinterpret_cast<GetRate_t>(GetProcAddress(av, "AVCFPlayerGetRate"));
    }
    if (HMODULE cf = GetModuleHandleW(L"CoreFoundation.dll")) {
        found.release = reinterpret_cast<void (*)(const void*)>(GetProcAddress(cf, "CFRelease"));
    }
    return found;
}

}  // namespace

namespace detail {

float SpeedFor(float rate) { return rate == 1.0f ? g_speed.load() : rate; }

void PrepareStreamSpeed(int sampleRate, unsigned bufferFrames) {
    audio::StreamSpeed* found = nullptr;
    if (sampleRate > 0 && bufferFrames > 0) {
        std::lock_guard lock(g_speedMake);
        for (auto& slot : g_speeds) {
            if (!slot) {
                slot = std::make_unique<audio::StreamSpeed>(sampleRate, bufferFrames);
            } else if (slot->SampleRate() != sampleRate || slot->Capacity() < bufferFrames) {
                continue;
            }
            found = slot.get();
            break;
        }
    }
    g_streamSpeed.store(found);
    g_streamSpeedFresh.store(true);
}

audio::StreamSpeed* StreamSpeedNow() {
    audio::StreamSpeed* speed = g_streamSpeed.load(std::memory_order_relaxed);
    if (!speed || g_speed.load(std::memory_order_relaxed) == 1.0f) return nullptr;
    if (g_streamSpeedFresh.exchange(false)) {
        std::lock_guard lock(g_speedUse);
        speed->Reset();
    }
    return speed;
}

bool StreamSpeedReady() { return g_streamSpeed.load(std::memory_order_relaxed) != nullptr; }
double StreamSpeedValue() { return g_speed.load(std::memory_order_relaxed); }
bool PitchFollowsSpeed() { return g_pitchFollows.load(std::memory_order_relaxed); }
std::mutex& StreamSpeedLock() { return g_speedUse; }

}  // namespace detail

bool SetPlaybackRate(double rate) {
    const RateApi api = Api();
    if (!std::isfinite(rate) || rate < kSlowest || rate > kFastest || !api.setRate || !api.getRate || !api.release) {
        return false;
    }
    float previous = g_speed.exchange(static_cast<float>(rate));
    if (previous == static_cast<float>(rate)) return true;
    detail::SpeedWantsStereo(rate != 1.0);
    // Changed at once only on a player that plays, held by the volume's follower (Apple sets its volume on the same
    // player) so that it cannot be freed meanwhile; a paused one takes the speed at its next play.
    void* followed = RetainFollowedPlayer();
    if (!followed) return true;
    if (api.getRate(followed) > 0.0f) api.setRate(followed, static_cast<float>(rate));
    api.release(followed);
    return true;
}

double PlaybackRate() { return g_speed.load(); }

void SetPitchFollowsRate(bool follows) { g_pitchFollows.store(follows); }
bool PitchFollowsRate() { return g_pitchFollows.load(); }

// When a song starts, or the player plays again, at a speed other than normal, Apple's clock (progress line, lyrics)
// stands nearly still until its rate changes, then jumps to where the sound is (seen 15/12/2026 on 1.1795). A moment
// after each start the rate is moved a hair, then set back.
void KeepClockMoving() {
    using Clock = std::chrono::steady_clock;
    static const void* song = nullptr;
    static Clock::time_point since{};
    static int step = 0;  // 0: waiting, 1: moved, 2: done for this start
    const float speed = g_speed.load();
    const bool plays = g_playStarts.exchange(false);
    if (speed == 1.0f) return;  // Apple's song is not looked up at the normal speed
    const void* now = detail::CurrentSong();
    if (now != song || plays) {
        song = now;
        since = Clock::now();
        step = 0;
    }
    if (!song || step == 2) return;
    const auto elapsed = Clock::now() - since;
    if (step == 0 && elapsed < kClockSettles) return;
    if (step == 1 && elapsed < kClockSettles + kClockNudge) return;
    const RateApi api = Api();
    void* followed = RetainFollowedPlayer();
    if (!followed || !api.setRate || !api.getRate || !api.release) return;
    if (api.getRate(followed) > 0.0f) api.setRate(followed, step == 0 ? speed * kNudgeFactor : speed);
    api.release(followed);
    step++;
}

namespace detail {

void SpeedPlayerPlays() { g_playStarts.store(true); }

}  // namespace detail

}  // namespace ampify::win::audio_hooks
