#include "fluid_drive.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace ampify::theme {

namespace {

// Of the 16 bands from 40 Hz to 16 kHz: up to about 180 Hz, then up to about 2.5 kHz.
constexpr std::size_t kBassBands = 4;
constexpr std::size_t kMidBands = 11;
constexpr std::int64_t kTooLateMs = 250;  // a hit read later than this is not shown
constexpr float kSurge = 11.0f;           // at the top of a full hit, the picture moves twelve times as fast
constexpr float kDarkest = .008f, kLightest = .8f;  // luminances of the wash for a black and for a white of the cover
constexpr float kSaturation = 1.15f;      // the mean of an area is greyer than what the eye keeps of it

constexpr double kLoudestFall = 0.1;      // LU a second: a quieter song sets its own scale within a minute or so
constexpr double kQuietest = -45;         // LUFS: a lasting near silence does not count as loud
constexpr double kQuietRange = 13;        // LU under the loudest part: as calm as it gets
constexpr float kCalm = .65f;             // the share of its forces a quiet passage loses
constexpr float kLeastStrength = .08f;

float Average(const std::vector<float>& levels, std::size_t first, std::size_t last) {
    last = std::min(last, levels.size());
    if (first >= last) return 0;
    float sum = 0;
    for (std::size_t i = first; i < last; i++) sum += std::clamp(levels[i], 0.0f, 1.0f);
    return sum / static_cast<float>(last - first);
}

float Approach(float from, float to, double seconds, double rise, double fall) {
    return to + (from - to) * static_cast<float>(std::exp(-seconds / (to > from ? rise : fall)));
}

float Wave(double time, double speed, double phase, float depth) {
    return 1 - depth + depth * static_cast<float>(std::sin(time * speed + phase));
}

float Linear(std::uint8_t channel) {
    const float value = static_cast<float>(channel) / 255.0f;
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

// The same hue at this luminance; a hue that cannot be as light (a pure blue) takes some white. Next to black, no hue
// is left to keep: grey.
LinearColour AtLuminance(LinearColour colour, float luminance) {
    const float now = Luminance(colour);
    if (now < 0.0005f) return {luminance, luminance, luminance};
    const float scale = std::min(luminance / now, 1 / std::max({colour.r, colour.g, colour.b}));
    colour = {colour.r * scale, colour.g * scale, colour.b * scale};
    const float white = std::max(0.0f, (luminance - now * scale) / (1 - now * scale));
    return {colour.r + (1 - colour.r) * white, colour.g + (1 - colour.g) * white, colour.b + (1 - colour.b) * white};
}

LinearColour Mix(const LinearColour& a, const LinearColour& b, float share) {
    return {a.r + (b.r - a.r) * share, a.g + (b.g - a.g) * share, a.b + (b.b - a.b) * share};
}

}  // namespace

float FluidDrive::Random() {
    m_random ^= m_random << 13, m_random ^= m_random >> 17, m_random ^= m_random << 5;
    return static_cast<float>(m_random) / 4294967296.0f;
}

float SongEnergy::Update(std::optional<double> lufs, double seconds) {
    float target = 1;
    if (lufs) {
        m_loudest = std::max({*lufs, m_loudest - kLoudestFall * seconds, kQuietest});
        target = static_cast<float>(std::clamp(1 - (m_loudest - *lufs) / kQuietRange, 0.0, 1.0));
    }
    m_energy = Approach(m_energy, target, seconds, 0.35, 1.3);  // a chorus lands, a quiet passage settles in
    return m_energy;
}

void FluidDrive::Become(const FluidLook& look) {
    m_bassShare = look.bass / 100, m_midShare = look.mids / 100, m_trebleShare = look.treble / 100;
    m_turbulence = look.turbulence / 100, m_dynamics = look.dynamics / 100;
}

FluidForces FluidDrive::Update(const std::vector<float>& levels, const audio::BeatHit& hit, std::int64_t nowMs,
                               bool playing, double seconds, std::optional<double> lufs) {
    const double dt = std::clamp(seconds, 0.0, 0.1);
    m_still = playing ? 0 : std::min(kSettleSeconds, m_still + dt);
    m_life = Approach(m_life, playing ? 1.0f : 0.0f, dt, 0.4, 0.5);
    m_bass = Approach(m_bass, playing ? Average(levels, 0, kBassBands) * m_bassShare : 0, dt, 0.035, 0.23);
    m_mid = Approach(m_mid, playing ? Average(levels, kBassBands, kMidBands) * m_midShare : 0, dt, 0.16, 0.38);
    m_treble = Approach(m_treble, playing ? Average(levels, kMidBands, levels.size()) * m_trebleShare : 0, dt, 0.03, 0.2);
    m_time += dt * m_life;
    // Paused, the passage stays what it was: the song goes on from there.
    if (playing) m_strength = std::max(kLeastStrength, 1 - kCalm * m_dynamics * (1 - m_energy.Update(lufs, dt)));
    const float force = m_life * m_strength;
    const float pulse = static_cast<float>(m_pulse.Update(hit, nowMs, dt)) * m_bassShare;

    FluidForces forces;
    forces.currents = {(.10f + .42f * m_bass + .18f * m_mid + .45f * pulse) * Wave(m_time, .47, 0, .2f) * force,
                       (.07f + .55f * m_mid + .06f * m_bass) * Wave(m_time, .63, 2, .22f) * force,
                       (.055f + .32f * m_bass + .12f * m_mid + .25f * pulse) * Wave(m_time, .79, 1.2, .34f) * force};
    forces.turbulence = (m_turbulence * (.7f + .6f * m_mid) + .8f * m_treble) * force;
    // The flow is too heavy to follow a beat: a hit alone only shows as a slow swell. The surge moves every fold on it.
    forces.surge = kSurge * pulse * force;
    if (!m_known || hit.count == m_count || nowMs < hit.atMs) {
        if (!m_known) m_count = hit.count;
        m_known = true;
        return forces;
    }
    m_count = hit.count;
    if (!playing || nowMs - hit.atMs > kTooLateMs || m_bassShare <= 0) return forces;
    // Side by side around a point near the middle, turning against each other: the picture bends there and nowhere else.
    const float strength = std::clamp(hit.force, 0.0f, 1.0f);
    const float angle = Random() * 2 * std::numbers::pi_v<float>;
    const float x = .28f + .44f * Random(), y = .32f + .36f * Random(), apart = .095f + .055f * Random();
    const float dx = std::cos(angle) * apart, dy = std::sin(angle) * apart;
    const float curl = (.3f + .6f * strength) * std::min(m_bassShare, 1.6f) * m_strength * (Random() < .5f ? 1.0f : -1.0f);
    const float radius = .09f + .08f * strength;
    forces.whirls = {FluidWhirl{x - dx, y - dy, radius, curl}, FluidWhirl{x + dx, y + dy, radius, -curl}};
    return forces;
}

float Luminance(const LinearColour& colour) { return 0.2126f * colour.r + 0.7152f * colour.g + 0.0722f * colour.b; }

FluidPalette FluidPaletteOf(const std::uint8_t* bgra, std::size_t size, std::size_t width, std::size_t height) {
    FluidPalette palette;
    if (width < kFluidSide || height < kFluidSide || size / 4 / width < height) return palette;
    for (std::size_t i = 0; i < palette.size(); i++) {
        const std::size_t column = i % kFluidSide, row = i / kFluidSide;
        const std::size_t left = column * width / kFluidSide, right = (column + 1) * width / kFluidSide;
        const std::size_t top = row * height / kFluidSide, bottom = (row + 1) * height / kFluidSide;
        LinearColour mean;
        for (std::size_t y = top; y < bottom; y++) {
            for (std::size_t x = left; x < right; x++) {
                const std::uint8_t* pixel = bgra + (y * width + x) * 4;
                mean.b += Linear(pixel[0]), mean.g += Linear(pixel[1]), mean.r += Linear(pixel[2]);
            }
        }
        const float share = 1 / static_cast<float>((right - left) * (bottom - top));
        mean = {mean.r * share, mean.g * share, mean.b * share};
        const float light = Luminance(mean);
        const auto push = [light](float channel) { return std::max(0.0f, light + (channel - light) * kSaturation); };
        palette[i] = AtLuminance({push(mean.r), push(mean.g), push(mean.b)}, kDarkest + (kLightest - kDarkest) * light);
    }
    return palette;
}

FluidPalette FluidPaletteFor(const FluidLook& look, const FluidPalette& artwork) {
    FluidPalette palette = artwork;
    if (!look.colours.empty()) {
        std::vector<LinearColour> named;
        for (const std::uint32_t colour : look.colours) {
            const auto channel = [colour](int shift) { return Linear(static_cast<std::uint8_t>(colour >> shift)); };
            named.push_back({channel(16), channel(8), channel(0)});
        }
        // From the first to the last across the first dye, a little along the second: every one gets its folds.
        for (std::size_t i = 0; i < palette.size(); i++) {
            constexpr float kEnd = kFluidSide - 1;
            const float along = (.75f * static_cast<float>(i % kFluidSide) + .25f * static_cast<float>(i / kFluidSide)) / kEnd;
            const float place = along * static_cast<float>(named.size() - 1);
            const std::size_t first = std::min(static_cast<std::size_t>(place), named.size() - 1);
            palette[i] = Mix(named[first], named[std::min(first + 1, named.size() - 1)], place - static_cast<float>(first));
        }
    }
    if (look.saturation == 100 && look.light == 100) return palette;
    for (LinearColour& colour : palette) {
        const float light = Luminance(colour);
        const auto push = [&](float channel) { return std::max(0.0f, light + (channel - light) * look.saturation / 100); };
        colour = AtLuminance({push(colour.r), push(colour.g), push(colour.b)}, light * look.light / 100);
    }
    return palette;
}

bool FluidColours::Follow(const FluidPalette& palette, bool atOnce) {
    if (atOnce || !m_known) {
        const bool changed = !m_known || m_shown != palette;
        m_known = true;
        m_done = 1;
        m_to = m_shown = palette;
        return changed;
    }
    if (palette == m_to) return false;
    m_from = m_shown;
    m_to = palette;
    m_done = 0;
    return false;
}

bool FluidColours::Update(double seconds, double fadeSeconds) {
    if (m_done >= 1) return false;
    m_done = std::min(1.0, m_done + std::max(0.0, seconds) / std::max(fadeSeconds, 0.001));
    const float share = static_cast<float>(m_done * m_done * (3 - 2 * m_done));
    for (std::size_t i = 0; i < m_shown.size(); i++) m_shown[i] = Mix(m_from[i], m_to[i], share);
    if (m_done >= 1) m_shown = m_to;  // not a rounding away from it
    return true;
}

}  // namespace ampify::theme
