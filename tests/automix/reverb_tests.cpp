#include <algorithm>
#include <cmath>
#include <vector>

#include "../../src/core/automix/reverb.hpp"
#include "../test.hpp"

using ampify::automix::Reverb;

namespace {

// What the reverb adds to a click on the left, or on both sides, `seconds` of it, in blocks of `block` frames.
std::vector<float> Click(int rate, double seconds, float left, float right, size_t block = 240) {
    Reverb reverb(rate);
    std::vector<float> out(static_cast<size_t>(seconds * rate) * 2);
    out[0] = left;
    out[1] = right;
    for (size_t at = 0; at < out.size() / 2; at += block) {
        reverb.Run(&out[at * 2], std::min(block, out.size() / 2 - at), 1, 1);
    }
    out[0] -= left;
    out[1] -= right;
    return out;
}

double EnergyDb(const std::vector<float>& sound, size_t from, size_t to, size_t channel) {
    double sum = 0;
    for (size_t i = from; i < to; i++) sum += static_cast<double>(sound[i * 2 + channel]) * sound[i * 2 + channel];
    return 10 * std::log10(sum);
}

}  // namespace

// The figures are the macOS reverb's own answer to a click, at the settings Apple's AutoMix gives it.
TEST_CASE(AutoMixReverb_AnswersAClickAsApplesDoes) {
    constexpr int kRate = 48000;
    const std::vector<float> out = Click(kRate, 6, 1, 0);
    for (size_t i = 0; i < 2411 * 2; i++) CHECK(out[i] == 0);
    CHECK_NEAR(out[2411 * 2], -0.047116, 2e-5);
    CHECK_NEAR(out[2411 * 2 + 1], -0.047116, 2e-5);
    CHECK_NEAR(out[2909 * 2], 0.0464, 1e-4);   // the second line: the other way round on the right
    CHECK_NEAR(out[2909 * 2 + 1], -0.0464, 1e-4);
    CHECK_NEAR(out[6018 * 2], 0.0212, 1e-4);   // through the first line and the third, either one first
    CHECK_NEAR(out[7110 * 2], 0.0206, 1e-4);   // the second and the fourth
    CHECK(std::abs(out[5320 * 2]) < 1e-6);     // the first and the second: gone on the left
    CHECK(std::abs(out[5320 * 2 + 1]) > 0.02);
    CHECK_NEAR(EnergyDb(out, 0, out.size() / 2, 0), -13.84, 0.05);
    CHECK_NEAR(EnergyDb(out, 0, out.size() / 2, 1), -13.78, 0.05);
}

TEST_CASE(AutoMixReverb_FallsBySixtyDecibelsInItsDecay) {
    for (const int rate : {24000, 44100, 96000}) {
        const std::vector<float> out = Click(rate, 4, 1, 1);
        const auto second = static_cast<size_t>(rate);
        const double early = EnergyDb(out, second, 2 * second, 0), late = EnergyDb(out, 3 * second, 4 * second, 0);
        CHECK_NEAR(late - early, -2 * 60 / Reverb::kDecaySeconds, 0.7);
        const auto first = static_cast<size_t>(std::lround(2411.0 * rate / 48000));
        CHECK(out[(first - 1) * 2] == 0);
        CHECK(out[first * 2] < -0.09f);  // both sides go in: twice one
    }
}

TEST_CASE(AutoMixReverb_TheBlocksMakeNoDifference) {
    CHECK(Click(48000, 1, 1, 0, 240) == Click(48000, 1, 1, 0, 77));
}

TEST_CASE(AutoMixReverb_CostsAndAddsNothingUntilFed) {
    Reverb reverb(48000);
    std::vector<float> song(480 * 2, 0.25f);
    CHECK(!reverb.Run(song.data(), 480, 0, 0));
    for (const float sample : song) CHECK(sample == 0.25f);
    Reverb none;
    CHECK(none.Empty());
    CHECK(!none.Run(song.data(), 480, 1, 1));
}

TEST_CASE(AutoMixReverb_EndsInSilence) {
    Reverb reverb(24000);
    std::vector<float> block(240 * 2, 0.5f);
    CHECK(reverb.Run(block.data(), 240, 0, 1));
    int blocks = 0;  // until the last that sounds: nothing comes out for the first 50 ms
    for (int block10ms = 1; block10ms <= 2000; block10ms++) {
        std::fill(block.begin(), block.end(), 0.0f);
        if (reverb.Run(block.data(), 240, 0, 0)) blocks = block10ms;
    }
    CHECK(blocks > 500);   // over 5 s to 60 dB down
    CHECK(blocks < 1500);  // and 15 s to silence
}
