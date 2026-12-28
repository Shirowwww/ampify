// Tests of Apple's stream at another speed (src/core/audio/stream_speed.hpp), on synthetic tones: how much Apple is
// asked for, how much Windows gets, and the pitch of what comes out.

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "../../src/core/audio/glide_clock.hpp"
#include "../../src/core/audio/stream_speed.hpp"
#include "../test.hpp"

using ampify::audio::GlideClock;
using ampify::audio::StreamSpeed;

namespace {

constexpr int kSpeedRate = 48000;
constexpr uint32_t kSpeedBlock = 480;  // 10 ms, a pass of Windows' shared mode

// The frequency of interleaved stereo `out` between two frames, from its rising zero crossings (left channel).
double ToneOf(const std::vector<float>& out, size_t from, size_t to) {
    size_t first = 0, last = 0, crossings = 0;
    for (size_t i = from + 1; i < to; i++) {
        if (out[(i - 1) * 2] < 0 && out[i * 2] >= 0) {
            if (crossings == 0) first = i;
            last = i;
            crossings++;
        }
    }
    return crossings > 1 ? (crossings - 1) * static_cast<double>(kSpeedRate) / static_cast<double>(last - first) : 0;
}

// Plays `seconds` of a 440 Hz tone through `speed` the way the hooks do: Windows has kSpeedBlock frames of room at
// each pass, Apple writes what InputFor asks. Returns what Windows got.
std::vector<float> Play(StreamSpeed& speed, double rate, bool pitchFollows, double seconds) {
    std::vector<float> out;
    double phase = 0;
    const double step = 2 * std::numbers::pi * 440 / kSpeedRate;
    while (out.size() < static_cast<size_t>(seconds * kSpeedRate) * 2) {
        const uint32_t in = StreamSpeed::InputFor(kSpeedBlock, rate, speed.Capacity());
        float* staging = speed.Staging();
        for (uint32_t i = 0; i < in; i++) {
            const float sample = static_cast<float>(0.5 * std::sin(phase));
            staging[i * 2] = staging[i * 2 + 1] = sample;
            phase += step;
        }
        const uint32_t frames = speed.OutputFor(in, rate, kSpeedBlock);
        const size_t at = out.size();
        out.resize(at + frames * 2);
        speed.Render(in, out.data() + at, frames, pitchFollows);
    }
    return out;
}

}  // namespace

// Each output has its rate and its buffer: headphones, a call's headset, a DAC at each of its rates.
TEST_CASE(StreamSpeed_EveryStreamFormatGetsOneHoweverManyCameBefore) {
    ampify::audio::StreamSpeeds speeds;
    for (const int rate : {16000, 44100, 48000, 88200, 96000, 176400, 192000}) {
        for (const uint32_t frames : {480u, 960u}) {
            StreamSpeed* made = speeds.For(rate, frames);
            REQUIRE(made != nullptr);
            CHECK(made->SampleRate() == rate && made->Capacity() >= frames);
            CHECK(speeds.For(rate, frames) == made);  // the same one for the next song
        }
    }
    CHECK(speeds.For(48000, 480) == speeds.For(48000, 480));
    CHECK(speeds.For(0, 480) == nullptr);
    CHECK(speeds.For(48000, 0) == nullptr);
}

TEST_CASE(StreamSpeed_ASampleThatIsNoSoundDoesNotStay) {
    constexpr unsigned kIn = 600, kOut = 480;
    ampify::audio::StreamSpeed speed(48000, 4800);
    std::vector<float> out(kOut * 2);
    for (int block = 0; block < 200; block++) {
        for (unsigned i = 0; i < kIn * 2; i++) speed.Staging()[i] = 0.1f * std::sin(0.03f * static_cast<float>(block * kIn + i / 2));
        if (block == 20) speed.Staging()[100] = std::numeric_limits<float>::quiet_NaN();
        speed.Render(kIn, out.data(), kOut, false);
    }
    CHECK(std::all_of(out.begin(), out.end(), [](float s) { return std::isfinite(s); }));
    CHECK(std::any_of(out.begin(), out.end(), [](float s) { return std::fabs(s) > 0.05f; }));
}

TEST_CASE(StreamSpeed_AsksAppleForTheRoomTimesTheSpeed) {
    CHECK(StreamSpeed::InputFor(480, 1.0, 4800) == 480);
    CHECK(StreamSpeed::InputFor(480, 0.5, 4800) == 240);
    CHECK(StreamSpeed::InputFor(480, 2.0, 4800) == 960);
    CHECK(StreamSpeed::InputFor(480, 2.0, 600) == 600);  // never more than the buffer Apple knows of
    CHECK(StreamSpeed::InputFor(0, 1.5, 4800) == 0);
}

TEST_CASE(StreamSpeed_GivesWindowsTheFramesOfTheSpeedOverTime) {
    StreamSpeed speed(kSpeedRate, 4800);
    uint64_t in = 0, out = 0;
    for (int pass = 0; pass < 1000; pass++) {
        const uint32_t frames = 441;
        in += frames;
        out += speed.OutputFor(frames, 1.5, 4800);
    }
    CHECK(std::fabs(static_cast<double>(out) - static_cast<double>(in) / 1.5) <= 1.0);
    CHECK(speed.OutputFor(900, 0.5, 1000) == 1000);  // never more than Windows has room for
}

TEST_CASE(StreamSpeed_KeepsThePitchAtAnotherSpeed) {
    for (const double rate : {0.5, 1.5, 2.0}) {
        StreamSpeed speed(kSpeedRate, 4800);
        const std::vector<float> out = Play(speed, rate, false, 2.0);
        CHECK_NEAR(ToneOf(out, kSpeedRate / 2, out.size() / 2), 440, 3);
    }
}

TEST_CASE(StreamSpeed_LetsThePitchFollowTheSpeedAsARecord) {
    for (const double rate : {0.5, 1.25, 2.0}) {
        StreamSpeed speed(kSpeedRate, 4800);
        const std::vector<float> out = Play(speed, rate, true, 1.0);
        CHECK_NEAR(ToneOf(out, 0, out.size() / 2), 440 * rate, 2);
    }
}

TEST_CASE(StreamSpeed_ARecordPlayedAtNormalSpeedIsTheSoundTwoFramesLate) {
    StreamSpeed speed(kSpeedRate, 4800);
    std::vector<float> in(kSpeedBlock * 2), out(kSpeedBlock * 2);
    for (uint32_t i = 0; i < kSpeedBlock; i++) speed.Staging()[i * 2] = speed.Staging()[i * 2 + 1] = in[i * 2] =
        static_cast<float>(i) / kSpeedBlock;
    speed.Render(kSpeedBlock, out.data(), kSpeedBlock, true);
    for (uint32_t i = 2; i < kSpeedBlock; i++) CHECK_NEAR(out[i * 2], in[(i - 2) * 2], 1e-6);
}

// A song that came to its own speed: out of the stretcher without a skip, a repeat or a hole, then sample for sample.
TEST_CASE(StreamSpeed_LeavesTheStretcherWithoutASkip) {
    for (const uint32_t block : {480u, 441u, 1056u}) {
        StreamSpeed speed(kSpeedRate, 4800);
        // Slow sweeps: the place in the song shows in the sound.
        std::vector<float> song(kSpeedRate * 6 * 2);
        double phase = 0;
        for (size_t i = 0; i < song.size() / 2; i++) {
            const double t = static_cast<double>(i) / kSpeedRate;
            phase += 2 * std::numbers::pi * (300 + 100 * t) / kSpeedRate;
            song[i * 2] = song[i * 2 + 1] = static_cast<float>(0.5 * std::sin(phase));
        }
        std::vector<float> out;
        size_t taken = 0, left = 0;
        while (out.size() < static_cast<size_t>(kSpeedRate) * 5 * 2) {
            const double now = std::min(1.0, 0.8 + 0.2 * static_cast<double>(taken) / kSpeedRate);
            if (taken > kSpeedRate * 2) speed.Straighten();
            const uint32_t in = speed.InputNow(block, now, speed.Capacity());
            std::copy_n(song.begin() + static_cast<std::ptrdiff_t>(taken * 2), in * 2, speed.Staging());
            taken += in;
            const uint32_t frames = speed.OutputFor(in, now, block);
            CHECK(frames + 1 >= block);  // Windows never runs short
            const size_t at = out.size();
            out.resize(at + frames * 2);
            speed.Render(in, out.data() + at, frames, false);
            if (!left && speed.Straight()) left = out.size() / 2;
        }
        REQUIRE(left > 0);
        CHECK(left < static_cast<size_t>(kSpeedRate) * 3);
        CHECK(taken < song.size() / 2);
        // Once out, the last frame heard is the last one Apple wrote.
        for (size_t i = 0; i < kSpeedRate; i++) CHECK(out[out.size() - 2 - i * 2] == song[(taken - 1 - i) * 2]);
        // And nothing jumps before: no step between two samples larger than the sweep's own.
        const double steepest = 0.5 * 2 * std::numbers::pi * 900 / kSpeedRate * 1.3;
        for (size_t i = kSpeedRate; i < out.size() / 2; i++) CHECK(std::abs(out[i * 2] - out[i * 2 - 2]) < steepest);
        for (size_t i = kSpeedRate; i + 480 < out.size() / 2; i += 480) {
            double loudest = 0;
            for (size_t j = i; j < i + 480; j++) loudest = std::max<double>(loudest, std::abs(out[j * 2]));
            CHECK(loudest > 0.25);  // no hole; the stretcher turned the tone's phase, so the crossing dips
        }
    }
}

// A song sent to 60 s, from `from` to its own speed over 12 s: Apple's clock gains `gains` on the sound for good, from
// the start on; the 0.15 s the stretcher holds are heard late until it is left.
double AheadAfterAGlide(double from, double gains) {
    GlideClock clock(60);
    CHECK(clock.Ahead() == 0);
    double heard = 0;
    for (int tick = 0; tick < 200; tick++) {
        const double at = tick * 0.1;
        const double speed = from + (1 - from) * std::min(1.0, at / 12);
        const double held = at < 14 ? 0.15 : 0;
        const double waiting = 0.02 * speed;
        const double ahead = held + gains * std::min(1.0, at / 10);
        clock.Sample(60 + heard + ahead - 0.03, heard + waiting + held, waiting, held);
        if (at > 1) CHECK_NEAR(clock.Ahead(), ahead, 0.05);
        heard += 0.1 * speed;
    }
    return clock.Ahead();
}

TEST_CASE(GlideClock_TellsHowFarApplesClockIsAheadOfTheSound) {
    CHECK_NEAR(AheadAfterAGlide(0.79, 0.86), 0.86, 0.002);
    CHECK_NEAR(AheadAfterAGlide(1.23, -0.97), -0.97, 0.002);
    CHECK_NEAR(AheadAfterAGlide(1.03, 0), 0, 0.002);  // what was held is given back: nothing is left to take off
}

TEST_CASE(StreamSpeed_AResetForgetsTheOldStream) {
    StreamSpeed speed(kSpeedRate, 4800);
    Play(speed, 1.5, true, 0.2);
    speed.Reset();
    std::vector<float> out(kSpeedBlock * 2, 1.0f);
    std::fill(speed.Staging(), speed.Staging() + kSpeedBlock * 2, 0.0f);
    speed.Render(kSpeedBlock, out.data(), kSpeedBlock, true);
    for (const float sample : out) CHECK(sample == 0.0f);
}
