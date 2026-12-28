#pragma once
// How the music moves `content: fluid`, and its colours. The mids feed the slow currents, the bass bends them, and each
// hit of the bass surges through every fold and adds two local whirls; the treble stirs small eddies when a theme asks for
// it. The music never touches the brightness, so nothing flashes. Portable.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "../audio/beat_pulse.hpp"
#include "fluid_field.hpp"
#include "fluid_look.hpp"

namespace ampify::theme {

// How loud a song is now next to its own loudest parts: the levels of the bands follow each passage and cannot tell.
class SongEnergy {
public:
    // `lufs`: the momentary loudness; nothing when it is not measured, and the energy goes back to 1. The result goes
    // from 0, a quiet passage, to 1, as loud as the song gets.
    float Update(std::optional<double> lufs, double seconds);

private:
    double m_loudest = -16;  // of the song so far, in LUFS; a guess at the start, so that a quiet intro counts as one
    float m_energy = 1;
};

class FluidDrive {
public:
    // Takes the turbulence of `look`, what it gives to the bass, the mids and the treble, and how it follows the loudness.
    void Become(const FluidLook& look);
    // `levels`: the bands of the analysis, 0 to 1, low notes first (audio::BarMeter). `hit`: the newest hit of the bass.
    // `lufs`: the momentary loudness of the song, when it is known.
    FluidForces Update(const std::vector<float>& levels, const audio::BeatHit& hit, std::int64_t nowMs, bool playing,
                       double seconds, std::optional<double> lufs = std::nullopt);
    // Paused for long enough that the flow has settled: the last picture can stay.
    bool Rests() const { return m_still >= kSettleSeconds; }

private:
    static constexpr double kSettleSeconds = 3;

    float Random();

    float m_bassShare = 1, m_midShare = 1, m_trebleShare = 0, m_turbulence = 0, m_dynamics = 1;
    SongEnergy m_energy;
    float m_strength = 1;  // of every force, from the energy of the passage
    float m_bass = 0, m_mid = 0, m_treble = 0;
    float m_life = 0;  // 0 paused, 1 playing: the currents rise and die out with it
    double m_time = 0;
    double m_still = kSettleSeconds;
    audio::BeatPulse m_pulse;
    bool m_known = false;  // the hit found at the start is an old one
    std::uint32_t m_count = 0;
    std::uint32_t m_random = 0x6d2b79f5;
};

struct LinearColour {
    float r = 0, g = 0, b = 0;
    bool operator==(const LinearColour&) const = default;
};
float Luminance(const LinearColour& colour);

// The cover as a wash of kFluidSide x kFluidSide colours, row by row, in linear light: the two dyes of a point say which
// of them it takes, so the folds carry the real colours of the artwork, next to each other as they are there.
inline constexpr std::size_t kFluidSide = 12;
inline constexpr LinearColour kNoArtwork{.03f, .03f, .03f};
struct FluidPalette : std::array<LinearColour, kFluidSide * kFluidSide> {
    FluidPalette() { fill(kNoArtwork); }
};

// The wash of an artwork's pixels (BGRA, row by row), nearly as light as the artwork: text over it needs a shade of its
// own. Without pixels, a dark grey.
FluidPalette FluidPaletteOf(const std::uint8_t* bgra, std::size_t size, std::size_t width, std::size_t height);
// The colours of `look` instead of the artwork's when it names some, with its saturation and its light.
FluidPalette FluidPaletteFor(const FluidLook& look, const FluidPalette& artwork);

// The colours on screen, gliding to those of a new song.
class FluidColours {
public:
    // True when the colours on screen changed at once: the first ones, or without a glide (`atOnce`).
    bool Follow(const FluidPalette& palette, bool atOnce);
    // True while they glide.
    bool Update(double seconds, double fadeSeconds);
    const FluidPalette& Shown() const { return m_shown; }

private:
    FluidPalette m_from{}, m_to{}, m_shown{};
    double m_done = 1;
    bool m_known = false;
};

}  // namespace ampify::theme
