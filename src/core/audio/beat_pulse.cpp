#include "beat_pulse.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::audio {

namespace {

constexpr std::int64_t kTooLateMs = 250;  // a hit read later than this is not shown
constexpr double kLowestPulse = 0.4;      // a hit always shows
constexpr double kUpSeconds = 0.05;       // of the usual pulse: a longer or shorter one rises in proportion
constexpr double kRest = 0.01;            // below this the pulse is over
constexpr double kEarly = 0.9;            // a hit this close to the end of a swing turns it
constexpr double kSettleSeconds = 3;      // without a hit, a swing goes back halfway
constexpr double kSwingRest = 0.002;      // this close to halfway, the swing is over

}  // namespace

BeatPulse::BeatPulse(double lengthMs, bool swings)
    : m_length(std::max(lengthMs, 1.0) / 1000), m_swings(swings), m_rest(swings ? 0.5 : 0), m_level(m_rest),
      m_target(m_rest), m_since(m_length) {}

double BeatPulse::Update(const BeatHit& hit, std::int64_t nowMs, double elapsedSeconds) {
    m_force = 0;
    if (!m_known) {
        m_known = true;
        m_count = hit.count;
    } else if (hit.count != m_count && nowMs >= hit.atMs) {
        m_count = hit.count;
        if (nowMs - hit.atMs <= kTooLateMs) m_force = std::clamp<double>(hit.force, kLowestPulse, 1.0);
    }
    const double dt = std::clamp(elapsedSeconds, 0.0, 0.5);
    if (m_swings) Swing(dt);
    else Pulse(dt);
    return m_level;
}

void BeatPulse::Pulse(double dt) {
    if (m_force > 0) m_top = m_force;
    if (m_top > m_level) {
        m_level = std::min(m_top, m_level + dt / (kUpSeconds * m_length * 1000 / kPulseMs));
        if (m_level >= m_top) m_top = 0;
    } else {
        m_top = 0;
        m_level *= std::exp(-dt * 3 / m_length);  // 5 % left at the end of its length
        if (m_level < kRest) m_level = 0;
    }
}

// A spring without a bounce, solved exactly: the same path at any frame rate, and no jerk when a hit turns it midway.
void BeatPulse::Swing(double dt) {
    m_since += dt;
    if (m_force > 0 && m_since >= m_length * kEarly) {
        m_side = -m_side;
        m_target = m_rest + m_side * m_force / 2;
        m_since = 0;
    } else if (m_since > std::max(kSettleSeconds, m_length * 2)) {
        m_target = m_rest;
    }
    const double pull = 4.7 / m_length;  // 5 % left at the end of its length
    const double away = m_level - m_target;
    const double carried = (m_speed + pull * away) * dt;
    const double left = std::exp(-pull * dt);
    m_level = std::clamp(m_target + (away + carried) * left, 0.0, 1.0);
    m_speed = (m_speed - pull * carried) * left;
    if (m_target == m_rest && std::abs(m_level - m_rest) < kSwingRest && std::abs(m_speed) < kSwingRest * pull) {
        m_level = m_rest;
        m_speed = 0;
    }
}

}  // namespace ampify::audio
