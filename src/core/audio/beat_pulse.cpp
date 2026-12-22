#include "beat_pulse.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::audio {

namespace {

constexpr std::int64_t kTooLateMs = 250;  // a hit read later than this is not shown
constexpr double kLowestPulse = 0.4;      // a hit always shows
constexpr double kUpSeconds = 0.05;
constexpr double kDownSeconds = 0.16;     // time constant
constexpr double kRest = 0.01;            // below this the pulse is over

}  // namespace

double BeatPulse::Update(const BeatHit& hit, std::int64_t nowMs, double elapsedSeconds) {
    const double dt = std::clamp(elapsedSeconds, 0.0, 0.5);
    if (!m_known) {
        m_known = true;
        m_count = hit.count;
    } else if (hit.count != m_count && nowMs >= hit.atMs) {
        m_count = hit.count;
        if (nowMs - hit.atMs <= kTooLateMs) m_top = std::clamp<double>(hit.force, kLowestPulse, 1.0);
    }
    if (m_top > m_level) {
        m_level = std::min(m_top, m_level + dt / kUpSeconds);
        if (m_level >= m_top) m_top = 0;
    } else {
        m_top = 0;
        m_level *= std::exp(-dt / kDownSeconds);
        if (m_level < kRest) m_level = 0;
    }
    return m_level;
}

}  // namespace ampify::audio
