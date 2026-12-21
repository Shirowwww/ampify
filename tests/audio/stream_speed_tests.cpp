// Tests of Apple's stream at another speed (src/core/audio/stream_speed.hpp), on synthetic tones: how much Apple is
// asked for, how much Windows gets, and the pitch of what comes out.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "../../src/core/audio/stream_speed.hpp"
#include "../test.hpp"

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

TEST_CASE(StreamSpeed_AResetForgetsTheOldStream) {
    StreamSpeed speed(kSpeedRate, 4800);
    Play(speed, 1.5, true, 0.2);
    speed.Reset();
    std::vector<float> out(kSpeedBlock * 2, 1.0f);
    std::fill(speed.Staging(), speed.Staging() + kSpeedBlock * 2, 0.0f);
    speed.Render(kSpeedBlock, out.data(), kSpeedBlock, true);
    for (const float sample : out) CHECK(sample == 0.0f);
}
