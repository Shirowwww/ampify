#pragma once

// How far Apple's clock is ahead of the sound while a song comes to its own speed (StreamSpeed), and after. Apple's
// player starts its clock with the first frame it wrote, at the point it was sent to. From then on the sound is behind
// those frames by what the stretcher holds, and the clock gains on them while it is asked for fewer than it would play (a
// song slowed down), or falls behind while it is asked for more, from its first second on. What the stretcher held is
// given back at the end; what the clock gained or lost stays: 0.86 s ahead for a song brought up from 0.79 times its
// speed in 26 s, 0.97 s behind for one brought down from 1.23 in 40 s, nothing from 1.03 (measured 25/12/2026, against
// recordings).

#include <cmath>

namespace ampify::audio {

class GlideClock {
public:
    GlideClock() = default;
    explicit GlideClock(double start) : m_start(start) {}  // the point of the song Apple's player was sent to

    // Every tenth of a second or so, in seconds: Apple's clock, the song's frames written since its stream started,
    // what waits of them in Windows' buffer and what the stretcher holds.
    void Sample(double clock, double written, double waiting, double held) {
        const double gained = clock + kBehind - (m_start + written - waiting);
        if (!(written > 0) || !std::isfinite(gained)) return;
        m_held = held;
        m_gained += (gained - m_gained) * kFollow;
    }

    // Seconds, less than none when it is behind.
    double Ahead() const { return m_gained + m_held; }

private:
    static constexpr double kBehind = 0.03;  // Apple's clock is that much behind the frames that play, at any speed
    static constexpr double kFollow = 0.2;

    double m_start = 0;
    double m_gained = 0;
    double m_held = 0;
};

}  // namespace ampify::audio
