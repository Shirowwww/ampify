#pragma once

// The beat a theme's `animation: <name> on-beat` follows (src/win/theme/theme_animations.*): a pulse for each hit of the
// bass (bass_hits.hpp), or a swing from one side to the other. Portable: the tests drive it with plain numbers.

#include <cstdint>
#include <vector>

namespace ampify::audio {

// The newest hit as the interface reads it. `count` moves with each hit; `atMs` is when it plays, on the clock of `nowMs`.
struct BeatHit {
    std::uint32_t count = 0;
    float force = 0;
    std::int64_t atMs = 0;
};

inline constexpr double kPulseMs = 500;   // how long a pulse takes to fall back
inline constexpr double kSwingMs = 1000;  // how long a swing takes from one side to the other

// The level of the beat, 0 to 1. A pulse goes up within a few frames of a hit, then back to 0 over its length. A swing
// goes to the other side on a hit, and settles halfway once the hits stop. One swing ends before the next starts: with
// faster hits, it turns on every second or fourth of them, and stays as wide.
class BeatPulse {
public:
    explicit BeatPulse(double lengthMs = kPulseMs, bool swings = false);
    double Update(const BeatHit& hit, std::int64_t nowMs, double elapsedSeconds);
    double Level() const { return m_level; }
    bool Rests() const { return m_level == m_rest && m_speed == 0; }

private:
    void Pulse(double dt);
    void Swing(double dt);

    double m_length;  // seconds
    bool m_swings;
    double m_rest;
    double m_level;
    double m_speed = 0;         // of a swing, a second
    double m_force = 0;         // of the hit that just landed, 0 for none
    double m_top = 0;           // where the pulse is going up to, 0 on its way down
    double m_side = 1;          // the swing's
    double m_target;            // where the swing is going
    double m_since = 0;         // seconds since the swing last turned
    bool m_known = false;       // m_count was read: the hit found at the start is an old one
    std::uint32_t m_count = 0;  // the last hit shown
};

inline constexpr int kBeatStepsPerSecond = 60;  // levels of a path
inline constexpr double kBeatStepMs = 1000.0 / kBeatStepsPerSecond;

// A pulse or a swing worked out ahead, from a hit to its rest: the interface hands the whole move to the compositor once
// a hit, instead of drawing every step of it.
class BeatPath {
public:
    struct Key {
        double atMs = 0;  // from the start of the move
        double level = 0;
    };

    explicit BeatPath(double lengthMs = kPulseMs, bool swings = false);
    // Reads the newest hit, which may play a little later. True when it starts a new move, from where the last one
    // stands at `nowMs`.
    bool Follow(const BeatHit& hit, std::int64_t nowMs);
    const BeatPulse& At(std::int64_t nowMs) const;
    // The levels to show, each until the next one.
    std::vector<Key> Keys() const;

private:
    std::vector<BeatPulse> m_steps;  // kBeatStepMs apart, the last one at rest
    std::int64_t m_startMs = 0;
    bool m_known = false;
    std::uint32_t m_count = 0;
};

}  // namespace ampify::audio
