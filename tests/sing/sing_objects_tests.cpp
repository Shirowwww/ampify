#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "../../src/core/sing/held_items.hpp"
#include "../../src/core/sing/object_voice.hpp"
#include "../../src/core/sing/studio_stream.hpp"
#include "../../src/core/sing/vocal_splitter.hpp"
#include "../test.hpp"

using namespace ampify::sing;

namespace {

constexpr int kRate = 48000;
constexpr size_t kObjects = 16;
constexpr double kPi = std::numbers::pi;
constexpr double kVoiceHz = 440, kMusicHz = 3000;

// The vocals of every song are all it has under 1 kHz.
struct LowModel : VocalModel {
    bool Run(const float* spectrum, float* vocals) override {
        const size_t split = 1000 * spec.fftSize / kModelRate;
        for (size_t i = 0; i < spec.SpectrumSize(); i++) {
            vocals[i] = (i / spec.frames) % spec.bins < split ? spectrum[i] : 0.0f;
        }
        return true;
    }
};

// Object 1 sings and plays, object 3 plays, object 7 carries a little of both (its reverb); the others are silent.
std::vector<float> Objects(double seconds) {
    const auto frames = static_cast<size_t>(seconds * kRate);
    std::vector<float> out(frames * kObjects, 0.0f);
    for (size_t i = 0; i < frames; i++) {
        const double t = static_cast<double>(i) / kRate;
        const double voice = std::sin(2 * kPi * kVoiceHz * t), music = std::sin(2 * kPi * kMusicHz * t);
        out[i * kObjects + 1] = static_cast<float>(0.3 * voice + 0.1 * music);
        out[i * kObjects + 3] = static_cast<float>(0.2 * music);
        out[i * kObjects + 7] = static_cast<float>(0.03 * voice + 0.02 * music);
    }
    return out;
}

std::vector<float> Sides() {
    std::vector<float> sides(kObjects * 2, 0.7071f);
    sides[2] = 1, sides[3] = 0;  // object 1 on the left
    sides[6] = 0, sides[7] = 1;  // object 3 on the right
    return sides;
}

std::vector<float> Play(StudioStream& stream, VocalSplitter& splitter, const std::vector<float>& song, double voice) {
    constexpr size_t kBlock = kRate / 100;
    const std::vector<float> sides = Sides();
    std::vector<float> out = song;
    for (size_t at = 0; at < out.size(); at += kBlock * kObjects) {
        stream.ProcessObjects(out.data() + at, kObjects, std::min(kBlock, (out.size() - at) / kObjects), sides.data(),
                              voice);
        while (stream.Work(splitter)) {
        }
    }
    return out;
}

// The level of a tone in one object, from `first` on over a second.
double Tone(const std::vector<float>& objects, size_t object, double hz, size_t first) {
    double real = 0, imag = 0;
    for (size_t i = 0; i < kRate; i++) {
        const double sample = objects[(first + i) * kObjects + object], turn = 2 * kPi * hz * static_cast<double>(i) / kRate;
        real += sample * std::cos(turn);
        imag += sample * std::sin(turn);
    }
    return 2 * std::hypot(real, imag) / kRate;
}

std::vector<std::uint8_t> Item(std::uint8_t value) { return std::vector<std::uint8_t>(12, value); }

bool Same(std::span<const std::uint8_t> held, const std::vector<std::uint8_t>& item) {
    return std::ranges::equal(held, item);
}

}  // namespace

TEST_CASE(Sing_ObjectVoiceGivesTheWholeObjectBackWhereAllIsVoice) {
    ObjectVoice voices(1);
    std::vector<float> object(kRate), fold(kRate * 2), out(kRate);
    for (size_t i = 0; i < object.size(); i++) {
        object[i] = static_cast<float>(0.3 * std::sin(0.05 * static_cast<double>(i)) + 0.1 * std::cos(1.3 * static_cast<double>(i)));
        fold[i * 2] = fold[i * 2 + 1] = object[i];
    }

    for (size_t at = 0; at < object.size(); at += 700) {  // blocks that never fall on a hop
        const size_t count = std::min<size_t>(700, object.size() - at);
        voices.Process(object.data() + at, fold.data() + at * 2, fold.data() + at * 2, count, out.data() + at);
    }

    double worst = 0;
    for (size_t i = 2 * ObjectVoice::kSize; i < out.size(); i++) {
        worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - object[i - ObjectVoice::kLatency]));
    }
    CHECK(worst < 1e-4);
}

TEST_CASE(Sing_StudioStreamTakesTheVoiceOutOfEachAtmosObject) {
    LowModel model;
    VocalSplitter splitter(model);
    StudioStream stream(kRate, kStandard, kObjects);
    const std::vector<float> song = Objects(4.0);

    const std::vector<float> out = Play(stream, splitter, song, 0.0);

    const size_t late = static_cast<size_t>(2.5 * kRate);
    CHECK_NEAR(stream.Delay(), 1.3, 1e-4);  // Apple's clock is held back by the same in stereo and in Atmos
    CHECK(stream.Misses() == 0);
    CHECK(Tone(out, 1, kVoiceHz, late) < 0.003);
    CHECK(Tone(out, 7, kVoiceHz, late) < 0.0003);
    CHECK_NEAR(Tone(out, 1, kMusicHz, late), 0.1, 0.002);
    CHECK_NEAR(Tone(out, 3, kMusicHz, late), 0.2, 0.004);
    CHECK_NEAR(Tone(out, 7, kMusicHz, late), 0.02, 0.0004);
    CHECK(Tone(out, 0, kMusicHz, late) == 0);
}

TEST_CASE(Sing_StudioStreamOnlyDelaysAtmosObjectsAtFullVoice) {
    LowModel model;
    VocalSplitter splitter(model);
    StudioStream stream(kRate, kStandard, kObjects);
    const std::vector<float> song = Objects(3.0);

    const std::vector<float> out = Play(stream, splitter, song, 1.0);

    const auto delay = static_cast<size_t>(std::llround(stream.Delay() * kRate));
    double worst = 0;
    for (size_t i = delay * kObjects; i < out.size(); i++) {
        worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - song[i - delay * kObjects]));
    }
    CHECK(worst < 1e-6);
}

TEST_CASE(Sing_StudioStreamTellsWhichFrameABlockTookInAndWhichIsHeard) {
    StudioStream stream(kRate, kStandard, kObjects);
    std::vector<float> block(480 * 3, 0.1f);  // fewer objects than the stream has
    const std::vector<float> sides = Sides();

    stream.ProcessObjects(block.data(), 3, 480, sides.data(), 0);
    stream.ProcessObjects(block.data(), 3, 480, sides.data(), 0);

    CHECK(stream.LastBlock().taken == 480);
    CHECK(stream.LastBlock().heard == 480 - std::llround(stream.Delay() * kRate));
}

TEST_CASE(Sing_HeldItemsGiveWhatAnObjectCarriedAtThatFrame) {
    HeldItems items(2);
    items.Take(1, 0, Item(1));
    items.Take(1, 480, Item(1));
    items.Take(1, 960, Item(2));

    CHECK(items.At(1, -5).empty());
    CHECK(Same(items.At(1, 959), Item(1)));
    CHECK(Same(items.At(1, 960), Item(2)));
    CHECK(items.At(0, 960).empty());

    items.Clear();
    CHECK(items.At(1, 960).empty());
}

TEST_CASE(Sing_HeldItemsKeepFiveSecondsOfAnObjectThatNeverStops) {
    HeldItems items(1);
    for (int i = 0; i < 2000; i++) items.Take(0, i * 480, Item(static_cast<std::uint8_t>(i)));

    CHECK(Same(items.At(0, 1500 * 480), Item(static_cast<std::uint8_t>(1500))));
    CHECK(items.At(0, 100 * 480).empty());  // written over long ago
}
