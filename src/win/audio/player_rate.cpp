// The speed of Apple's player (Ampify.player.setRate). Apple Music plays and pauses its player through
// AVCFPlayerSetRate, at 1 and 0 only. AutoMix's hook on that function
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
#include <optional>
#include <utility>

#include <windows.h>

#include "../../core/audio/glide_clock.hpp"
#include "../../core/audio/stream_speed.hpp"
#include "../../core/automix/mix_plan.hpp"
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
constexpr auto kStereoAskEvery = std::chrono::seconds(1);

// One StreamSpeed per sample rate and buffer size, made when a stream needs it and never freed: the audio thread of a
// stream on its way out may still be in it. The audio threads use it one at a time (g_speedUse).
constexpr size_t kSpeedSlots = 8;
std::mutex g_speedMake;
std::array<std::unique_ptr<audio::StreamSpeed>, kSpeedSlots> g_speeds;  // under g_speedMake
std::atomic<audio::StreamSpeed*> g_streamSpeed{nullptr};                // the stream Ampify follows now
std::atomic<bool> g_streamSpeedFresh{false};  // that stream is new: nothing of the one before is played
std::mutex g_speedUse;

// The speed of AutoMix's next song on its way to its own (ArmStreamGlide), and the one its stream is on.
struct Glide {
    double from = 1;
    double seconds = 0;
    const void* song = nullptr;  // Apple's item, only to compare
    double start = 0;            // the point it was sent to
};
constexpr double kSettleSeconds = 2;
constexpr double kClockRest = 2;     // seconds of the song after the glide until its clock is known for good
constexpr double kGlideRest = 0.25;  // at its own speed before it leaves the stretcher, which holds less than that
std::mutex g_glideLock;  // held for a few loads and stores: the audio thread takes it too
std::optional<Glide> g_glideArmed;
Glide g_glide;                       // of the stream followed
double g_glidePlayed = 0;            // seconds of that song played since its start, or since it was told to settle
int g_glideRate = 0;                 // that stream's sample rate
double g_glideWritten = 0;           // seconds of the song in that stream so far
double g_glideHeld = 0;              // of them, those the stretcher holds back,
double g_glideWaiting = 0;           // and those waiting in Windows' buffer
audio::GlideClock g_glideClock;
bool g_paused = false;               // Apple's player was told to pause since: its stream runs on, its clock does not
const void* g_clockSong = nullptr;   // the song whose clock is ahead (GlideClockAhead), while its stream lasts
const void* g_leftSong = nullptr;    // the one before: Apple's queue still says it plays as the next one's stream opens
double g_leftAhead = 0;              // what its clock was ahead by, and since when it is the one before
std::chrono::steady_clock::time_point g_leftAt{};
constexpr auto kLeftFor = std::chrono::seconds(1);  // the queue has moved on by then
std::atomic<bool> g_gliding{false};  // the stream followed started on a glide
std::atomic<bool> g_clockCounted{false};  // and for a moment after it: what drains then moves its clock too
double g_glideEnd = -1;                   // g_glideWritten when it was over, or -1

double GlideSpeed() {
    if (!g_gliding.load(std::memory_order_relaxed)) return 1;
    std::lock_guard lock(g_glideLock);
    return automix::Pace{g_glide.from, g_glide.seconds}.At(g_glidePlayed);
}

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

void PrepareStreamSpeed(int sampleRate, unsigned bufferFrames, bool next) {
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
    {
        std::lock_guard lock(g_glideLock);
        // A stream Apple's player opens for a seek is the current song's: it takes no glide, and the mix is off.
        std::optional<Glide> armed = std::exchange(g_glideArmed, std::nullopt);
        if (!next) armed.reset();
        g_gliding.store(found && armed);
        g_clockCounted.store(found && armed);
        g_glideEnd = -1;
        if (armed) g_glide = *armed;
        g_leftSong = g_clockSong;  // none after a seek (SpeedPlayerSeeks): that is the same song's stream
        g_leftAt = std::chrono::steady_clock::now();
        g_leftAhead = g_glideClock.Ahead();
        g_glidePlayed = g_glideWritten = g_glideHeld = g_glideWaiting = 0;
        g_glideRate = sampleRate;
        g_glideClock = audio::GlideClock(g_glide.start);
        g_clockSong = g_gliding.load() ? g_glide.song : nullptr;  // on a new stream Apple's clock is right again
    }
    g_streamSpeed.store(found);
    g_streamSpeedFresh.store(true);
}

audio::StreamSpeed* StreamSpeedNow() {
    audio::StreamSpeed* speed = g_streamSpeed.load(std::memory_order_relaxed);
    const bool gliding = g_gliding.load(std::memory_order_relaxed);
    if (!speed || (g_speed.load(std::memory_order_relaxed) == 1.0f && !gliding)) return nullptr;
    if (g_streamSpeedFresh.exchange(false)) {
        std::lock_guard lock(g_speedUse);
        speed->Reset();
    }
    return speed;
}

bool StreamSpeedReady() { return g_streamSpeed.load(std::memory_order_relaxed) != nullptr; }
double StreamSpeedValue() { return g_speed.load(std::memory_order_relaxed) * GlideSpeed(); }

unsigned StreamSpeedAsks(unsigned space, unsigned most) {
    audio::StreamSpeed* speed = StreamSpeedNow();
    if (!speed) return space;
    std::lock_guard lock(g_speedUse);
    return speed->InputNow(space, StreamSpeedValue(), most);
}

bool StreamClockCounted() { return g_clockCounted.load(std::memory_order_relaxed); }

void StreamSpeedPlayed(unsigned frames, double held, double waiting) {
    if (!StreamClockCounted()) return;
    std::lock_guard lock(g_glideLock);
    if (g_glideRate <= 0) return;
    const double seconds = static_cast<double>(frames) / g_glideRate;
    g_glidePlayed += seconds;
    g_glideWritten += seconds;
    g_glideHeld = held;
    g_glideWaiting = waiting;
}

void ArmStreamGlide(const void* song, double start, double from, double seconds) {
    std::lock_guard lock(g_glideLock);
    g_glideArmed = Glide{from, seconds, song, start};
}

void DisarmStreamGlide() {
    std::lock_guard lock(g_glideLock);
    g_glideArmed.reset();
}

void SettleStreamGlide() {
    std::lock_guard lock(g_glideLock);
    // The next song's stream may not be open yet: it then starts on what is left of a glide, not on the whole of it.
    if (g_glideArmed) g_glideArmed->seconds = std::min(g_glideArmed->seconds, kSettleSeconds);
    const double left = g_glide.seconds - g_glidePlayed;
    if (!g_gliding.load() || left <= kSettleSeconds) return;
    g_glide.from = automix::Pace{g_glide.from, g_glide.seconds}.At(g_glidePlayed);
    g_glide.seconds = kSettleSeconds;
    g_glidePlayed = 0;
}

bool StreamGlideOver() {
    if (!g_gliding.load(std::memory_order_relaxed) || g_speed.load(std::memory_order_relaxed) != 1.0f) return false;
    std::lock_guard lock(g_glideLock);
    return g_glidePlayed >= g_glide.seconds + kGlideRest;
}

void EndStreamGlide() {
    g_gliding.store(false);
    g_streamSpeedFresh.store(true);  // a speed set later starts afresh
    std::lock_guard lock(g_glideLock);
    g_glideEnd = g_glideWritten;
}

double GlideClockAhead(const void* song) {
    std::lock_guard lock(g_glideLock);
    if (!song) return 0;
    if (song == g_clockSong) return g_glideClock.Ahead();
    return song == g_leftSong && std::chrono::steady_clock::now() - g_leftAt < kLeftFor ? g_leftAhead : 0;
}

bool GlideClockKnown() {
    std::lock_guard lock(g_glideLock);
    return g_clockSong && !StreamClockCounted();
}

// A song on a glide keeps its pitch, as the one it is mixed with does.
bool PitchFollowsSpeed() {
    return g_pitchFollows.load(std::memory_order_relaxed) &&
           !(g_gliding.load(std::memory_order_relaxed) && g_speed.load(std::memory_order_relaxed) == 1.0f);
}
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
    if (api.getRate(followed) > 0.0f) {
        api.setRate(followed, static_cast<float>(rate));
        std::lock_guard lock(g_glideLock);
        g_clockSong = nullptr;  // told a speed, Apple's player puts its clock where the sound is
    }
    api.release(followed);
    return true;
}

double PlaybackRate() { return g_speed.load(); }

void SetPitchFollowsRate(bool follows) { g_pitchFollows.store(follows); }
bool PitchFollowsRate() { return g_pitchFollows.load(); }

namespace {

// Apple's clock against the frames of a song on a glide (GlideClock), until a moment after it.
void FollowGlideClock() {
    if (!g_clockCounted.load(std::memory_order_relaxed)) return;
    detail::SongNow now;
    if (!detail::SongPlayingNow(now, false)) return;
    double ahead = 0;
    {
        std::lock_guard lock(g_glideLock);
        if (now.item == g_clockSong && !g_paused) {
            g_glideClock.Sample(now.clock, g_glideWritten, g_glideWaiting, g_glideHeld);
        }
        if (g_glideEnd < 0 || g_glideWritten < g_glideEnd + kClockRest) return;
        g_clockCounted.store(false);
        if (g_clockSong) ahead = g_glideClock.Ahead();
    }
    detail::Note("Player: Apple's stream at its own speed again, played as it comes, its clock " +
                 detail::Fixed(ahead, 2) + " s ahead, corrected");
}

}  // namespace

// When a song starts, or the player plays again, at a speed other than normal, Apple's clock (progress line, lyrics)
// stands nearly still until its rate changes, then jumps to where the sound is (seen 15/12/2026 on 1.1795). A moment
// after each start the rate is moved a hair, then set back.
void KeepClockMoving() {
    FollowGlideClock();
    detail::KeepOwnEnd();
    using Clock = std::chrono::steady_clock;
    static const void* song = nullptr;
    static Clock::time_point since{};
    static int step = 0;  // 0: waiting, 1: moved, 2: done for this start
    const float speed = g_speed.load();
    const bool plays = g_playStarts.exchange(false);
    if (speed == 1.0f) return;  // Apple's song is not looked up at the normal speed
    static Clock::time_point asked{};
    if (Clock::now() - asked >= kStereoAskEvery) {
        asked = Clock::now();
        detail::KeepStereoWish();
    }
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

void SpeedPlayerPlays() {
    g_playStarts.store(true);
    // Played again, Apple's player puts its clock right by itself within seven seconds; with what was taken off before,
    // it would then be 0.2 s late (24/12/2026).
    std::lock_guard lock(g_glideLock);
    if (std::exchange(g_paused, false)) g_clockSong = nullptr;
}

void SpeedPlayerPauses() {
    std::lock_guard lock(g_glideLock);
    g_paused = true;
}

void SpeedPlayerSeeks(const void* song) {
    std::lock_guard lock(g_glideLock);
    if (!song || song == g_clockSong) g_clockSong = nullptr;
}

}  // namespace detail

}  // namespace ampify::win::audio_hooks
