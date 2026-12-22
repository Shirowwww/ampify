#pragma once

// The beat a theme's `animation: <name> on-beat` follows (src/win/theme/theme_animations.*), from the bands of the
// analysis. Portable: the tests drive it with plain band levels.

#include <cstdint>
#include <vector>

namespace ampify::audio {

// One pulse, 0 to 1: up within a frame or two of a hit, then back to rest over about half a second. A hit is a rise of
// the bands that stands out from the rises of the last second or so, the bass counting most, so a held bass note does
// not keep it up. Its height follows the strongest hits lately: a quiet song pulses as much as a loud one.
class BeatPulse {
public:
    // `bandsDb` is the newest frame, numbered `frame` (the same number is the same frame, read once), or null while
    // nothing plays: the pulse then goes back to rest.
    double Update(const std::vector<float>* bandsDb, std::uint64_t frame, double elapsedSeconds);
    double Level() const { return m_level; }

private:
    void Hear(const std::vector<float>& bandsDb);

    std::vector<float> m_previous;  // the last frame's bands, empty before the first
    std::uint64_t m_frame = 0;
    float m_loudest = -30.0f;       // dB of the loudest band lately
    double m_usualRise = 0;         // dB, the average rise lately
    double m_strongRise = 0;        // dB, the strongest lately
    double m_sinceFrame = 0;        // seconds
    double m_sinceHit = 1;          // seconds
    double m_top = 0;               // where the pulse is going up to, 0 on its way down
    double m_level = 0;
};

}  // namespace ampify::audio
