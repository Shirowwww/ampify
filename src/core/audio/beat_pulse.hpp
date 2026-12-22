#pragma once

// The beat a theme's `animation: <name> on-beat` follows (src/win/theme/theme_animations.*): one pulse for each hit of
// the bass (bass_hits.hpp). Portable: the tests drive it with plain numbers.

#include <cstdint>

namespace ampify::audio {

// The newest hit as the interface reads it. `count` moves with each hit; `atMs` is when it plays, on the clock of `nowMs`.
struct BeatHit {
    std::uint32_t count = 0;
    float force = 0;
    std::int64_t atMs = 0;
};

// One pulse, 0 to 1: up within a few frames of a hit, then back to rest over about half a second.
class BeatPulse {
public:
    double Update(const BeatHit& hit, std::int64_t nowMs, double elapsedSeconds);
    double Level() const { return m_level; }

private:
    bool m_known = false;       // m_count was read: the hit found at the start is an old one
    std::uint32_t m_count = 0;  // the last hit shown
    double m_top = 0;           // where the pulse is going up to, 0 on its way down
    double m_level = 0;
};

}  // namespace ampify::audio
