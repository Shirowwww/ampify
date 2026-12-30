// `content: fluid`: the field, what the music does to it, and its colours (src/core/theme/fluid_field.hpp, fluid_drive.hpp).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "../../src/core/theme/fluid_drive.hpp"
#include "../../src/core/theme/fluid_field.hpp"
#include "../../src/core/theme/fluid_look.hpp"
#include "../test.hpp"

namespace {

namespace th = ampify::theme;
using ampify::audio::BeatHit;

constexpr double kFrame = 1.0 / 30;

struct Played {
    th::FluidField field;
    th::FluidDrive drive;
    BeatHit hit;
    std::int64_t nowMs = 1000;
    int whirls = 0;
    std::optional<double> lufs;

    Played() = default;
    explicit Played(const th::FluidLook& look) {
        field.Become(look);
        drive.Become(look);
    }

    // `seconds` of a song whose bass and mids stand at `level`, with a hit every half second.
    void Play(double seconds, float level, bool playing = true) {
        const std::vector<float> levels(16, level);
        for (int frame = 0; frame < static_cast<int>(seconds / kFrame); frame++) {
            nowMs += 33;
            if (level > 0 && frame % 15 == 0) hit = {hit.count + 1, level, nowMs};
            const th::FluidForces forces = drive.Update(levels, hit, nowMs, playing, kFrame, lufs);
            whirls += forces.whirls.has_value();
            field.Step(forces, static_cast<float>(kFrame));
        }
    }
};

float Spread(const std::vector<float>& values) {
    const auto [low, high] = std::minmax_element(values.begin(), values.end());
    return *high - *low;
}

// How far the first dye moves in one picture, on average over two seconds of a loud song.
float Flow(const th::FluidLook& look) {
    Played song(look);
    song.Play(3, 0.6f);
    float moved = 0;
    for (int frame = 0; frame < 60; frame++) {
        const std::vector<float> before = song.field.Dye();
        song.Play(kFrame * 1.01, 0.6f);
        for (std::size_t i = 0; i < before.size(); i++) moved += std::fabs(song.field.Dye()[i] - before[i]);
    }
    return moved;
}

// A cover whose left half has one colour and the right half another (0xRRGGBB), and its wash.
th::FluidPalette Cover(std::uint32_t left, std::uint32_t right) {
    constexpr std::size_t kSide = 48;
    std::vector<std::uint8_t> pixels;
    for (std::size_t i = 0; i < kSide * kSide; i++) {
        const std::uint32_t colour = i % kSide < kSide / 2 ? left : right;
        for (int shift : {0, 8, 16}) pixels.push_back(static_cast<std::uint8_t>(colour >> shift));
        pixels.push_back(255);
    }
    return th::FluidPaletteOf(pixels.data(), pixels.size(), kSide, kSide);
}

}  // namespace

TEST_CASE(Fluid_FlowsFasterWithTheBassAndSettlesOncePaused) {
    Played quiet, loud;
    CHECK(quiet.drive.Rests());
    quiet.Play(4, 0);
    loud.Play(4, 0.8f);
    CHECK(quiet.whirls == 0 && loud.whirls > 4);
    CHECK(quiet.field.Speed() > 0.001f);
    CHECK(loud.field.Speed() > 2 * quiet.field.Speed());
    CHECK(!loud.drive.Rests());

    loud.Play(3.2, 0, false);
    CHECK(loud.drive.Rests());
    CHECK(loud.field.Speed() < 0.004f);
}

TEST_CASE(Fluid_AHitOfTheBassMovesThePictureAtLeastThreeTimesAsFast) {
    Played song;
    song.Play(5, 0.6f);
    std::vector<float> moves;
    for (int frame = 0; frame < 15; frame++) {
        const std::vector<float> before = song.field.Dye();
        song.Play(kFrame * 1.01, 0);  // the hit itself, then nothing new until the next one
        float moved = 0;
        for (size_t i = 0; i < before.size(); i++) moved += std::fabs(song.field.Dye()[i] - before[i]);
        moves.push_back(moved);
        if (frame == 4) {
            song.hit = {song.hit.count + 1, 0.7f, song.nowMs};
            moves.assign(1, moves.back());
        }
    }
    CHECK(*std::max_element(moves.begin() + 1, moves.end()) > 3 * moves.front());
}

TEST_CASE(Fluid_StaysBoundedAndKeepsItsFoldsOverAWholeSong) {
    Played song;
    song.Play(90, 1);
    for (const std::vector<float>* dye : {&song.field.Dye(), &song.field.Ink()}) {
        CHECK(std::all_of(dye->begin(), dye->end(), [](float value) { return value >= 0 && value <= 1; }));
        CHECK(Spread(*dye) > 0.4f);
    }
}

TEST_CASE(Fluid_AHitFoundAtTheStartOrReadLateMovesNothing) {
    th::FluidDrive drive;
    const std::vector<float> levels(16, 0.5f);
    CHECK(!drive.Update(levels, {7, 1, 900}, 1000, true, kFrame).whirls);
    CHECK(!drive.Update(levels, {8, 1, 200}, 1033, true, kFrame).whirls);
    CHECK(!drive.Update(levels, {9, 1, 1100}, 1066, true, kFrame).whirls);  // still to come
    const th::FluidForces forces = drive.Update(levels, {9, 1, 1100}, 1101, true, kFrame);
    CHECK(forces.whirls && (*forces.whirls)[0].curl == -(*forces.whirls)[1].curl);
}

TEST_CASE(Fluid_TheWashKeepsTheHuesOfTheCoverWhereTheyAre) {
    const th::FluidPalette wash = Cover(0x8fb4d8, 0xc8784a);
    for (std::size_t row = 0; row < th::kFluidSide; row++) {
        const th::LinearColour& left = wash[row * th::kFluidSide];
        const th::LinearColour& right = wash[row * th::kFluidSide + th::kFluidSide - 1];
        CHECK(left.b > 1.5f * left.r && right.r > 1.5f * right.b);
    }
    const th::FluidPalette shades = Cover(0x202020, 0xd0d0d0);
    CHECK(std::fabs(shades[0].r - shades[0].b) < 1e-4f);
    CHECK(th::Luminance(shades[0]) < 0.4f * th::Luminance(shades[th::kFluidSide - 1]));
}

TEST_CASE(Fluid_TheWashIsAlmostAsLightAsTheCover) {
    CHECK(th::Luminance(Cover(0xffffff, 0xffffff)[0]) > 0.75f);
    CHECK(th::Luminance(Cover(0x000000, 0x000000)[0]) < 0.02f);
    for (const th::FluidPalette& wash : {Cover(0xffffff, 0xffff00), Cover(0x0000ff, 0x000000), Cover(0x00ffff, 0xff00ff)}) {
        for (const th::LinearColour& colour : wash) {
            CHECK(std::min({colour.r, colour.g, colour.b}) >= 0 && std::max({colour.r, colour.g, colour.b}) <= 1.001f);
        }
    }
}

TEST_CASE(Fluid_WithoutPixelsTheWashIsGrey) {
    const std::vector<std::uint8_t> few(16, 200);
    CHECK(th::FluidPaletteOf(nullptr, 0, 0, 0) == th::FluidPalette());
    CHECK(th::FluidPaletteOf(few.data(), few.size(), 48, 48) == th::FluidPalette());
}

TEST_CASE(Fluid_ColoursGlideToThoseOfTheNextSong) {
    const th::FluidPalette first = Cover(0x2a3f6b, 0xd2572f);
    const th::FluidPalette next = Cover(0x7a1f63, 0x2fb7c4);
    th::FluidColours colours;
    CHECK(colours.Follow(first, false) && colours.Shown() == first);
    CHECK(!colours.Follow(next, false) && colours.Shown() == first);
    CHECK(colours.Update(0.8, 1.6) && colours.Shown() != first && colours.Shown() != next);
    CHECK(colours.Update(1, 1.6) && colours.Shown() == next);
    CHECK(!colours.Update(1, 1.6));
    CHECK(colours.Follow(first, true) && colours.Shown() == first);
}

TEST_CASE(Fluid_EachOptionOfTheFlowDoesWhatItSays) {
    const auto with = [](float th::FluidLook::*option, float value) {
        th::FluidLook look;
        look.*option = value;
        return Flow(look);
    };
    const float usual = Flow({});
    CHECK(with(&th::FluidLook::speed, 40) < 0.7f * usual);
    CHECK(with(&th::FluidLook::speed, 200) > 1.2f * usual);
    CHECK(with(&th::FluidLook::speed, 0) < 0.3f * usual);
    CHECK(with(&th::FluidLook::viscosity, 100) < 0.8f * usual);
    CHECK(with(&th::FluidLook::bass, 0) < 0.7f * usual);

    // The surge of the bass hides the small eddies: they are measured without it.
    th::FluidLook still, turbulent, bright;
    still.bass = turbulent.bass = bright.bass = 0;
    turbulent.turbulence = 60;
    bright.treble = 150;
    CHECK(Flow(turbulent) > 1.5f * Flow(still));
    CHECK(Flow(bright) > 1.5f * Flow(still));
}

TEST_CASE(Fluid_WithoutBassAHitMovesNothing) {
    th::FluidLook look;
    look.bass = 0;
    Played song(look);
    song.Play(3, 0.8f);
    CHECK(song.whirls == 0);
}

TEST_CASE(Fluid_EveryOptionAtItsEndsStaysBounded) {
    for (const th::FluidOption& option : th::kFluidOptions) {
        for (float value : {option.least, option.most}) {
            th::FluidLook look;
            look.*option.value = value;
            Played song(look);
            song.Play(4, 1);
            const std::vector<float>& dye = song.field.Dye();
            CHECK(std::all_of(dye.begin(), dye.end(), [](float dyed) { return dyed >= 0 && dyed <= 1; }));
            CHECK(Spread(dye) > 0.3f);
            CHECK(std::isfinite(song.field.Speed()));
        }
    }
}

TEST_CASE(Fluid_ALookCanChangeTheColoursOfTheCover) {
    const th::FluidPalette cover = Cover(0x8fb4d8, 0xc8784a);
    CHECK(th::FluidPaletteFor({}, cover) == cover);

    th::FluidLook look;
    look.saturation = 0;
    look.light = 50;
    const th::LinearColour grey = th::FluidPaletteFor(look, cover)[0];
    CHECK(std::fabs(grey.r - grey.b) < 1e-3f);
    CHECK(std::fabs(th::Luminance(grey) - 0.5f * th::Luminance(cover[0])) < 0.01f);

    th::FluidLook named;
    named.colours = {0x0000ff, 0xff0000};
    const th::FluidPalette own = th::FluidPaletteFor(named, cover);
    CHECK(own.front().b > 0.95f && own.front().r < 0.05f);
    CHECK(own.back().r > 0.95f && own.back().b < 0.05f);
}

TEST_CASE(Fluid_AQuietPassageFlowsCalmerThanTheLoudOnesOfTheSameSong) {
    const auto speed = [](float dynamics, std::optional<double> then) {
        th::FluidLook look;
        look.dynamics = dynamics;
        Played song(look);
        song.lufs = -9;
        song.Play(10, 0.6f);
        song.lufs = then;
        song.Play(8, 0.6f);
        return song.field.Speed();
    };
    const float loud = speed(100, -9);
    const float quiet = speed(100, -24);
    CHECK(quiet < 0.6f * loud);
    CHECK(speed(200, -24) < 0.6f * quiet);
    CHECK(speed(0, -24) == speed(0, -9));
    CHECK(speed(100, std::nullopt) == loud);  // not measured: as strong as ever
}

TEST_CASE(Fluid_TheEnergyOfASongIsItsLoudnessNextToItsOwnLoudestParts) {
    const auto after = [](th::SongEnergy& energy, double lufs, double seconds) {
        float now = 0;
        for (double at = 0; at < seconds; at += kFrame) now = energy.Update(lufs, kFrame);
        return now;
    };
    th::SongEnergy pop;
    CHECK(after(pop, -30, 8) < 0.1f);    // a quiet intro, before anything loud was heard
    CHECK(after(pop, -8, 2) > 0.95f);    // the chorus lands at once
    CHECK(after(pop, -20, 8) < 0.25f);
    CHECK(after(pop, -8.5, 2) > 0.9f);

    th::SongEnergy hushed;
    after(hushed, -26, 120);
    CHECK(after(hushed, -26, 5) > 0.9f);  // a song that is quiet all along is not held back for good
}
