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
constexpr std::size_t kLongestPath = 2000;  // steps: a swing of several seconds that settles
constexpr double kSeen = 0.004;             // a smaller move of the level is a fraction of a pixel on a cover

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

BeatPath::BeatPath(double lengthMs, bool swings) : m_steps{BeatPulse(lengthMs, swings)} {}

bool BeatPath::Follow(const BeatHit& hit, std::int64_t nowMs) {
    if (m_known && hit.count == m_count) return false;
    BeatPulse beat = At(nowMs);
    const bool first = !m_known;
    m_known = true;
    m_count = hit.count;
    if (first) beat.Update(hit, nowMs, 0);  // the hit found at the start is an old one
    m_startMs = nowMs;
    m_steps.assign(1, beat);
    if (first) return false;
    std::int64_t at = nowMs;
    while (m_steps.size() < kLongestPath && (at < hit.atMs || at == nowMs || !beat.Rests())) {
        at = nowMs + std::llround(static_cast<double>(m_steps.size()) * kBeatStepMs);
        beat.Update(hit, at, kBeatStepMs / 1000);
        m_steps.push_back(beat);
    }
    return true;
}

const BeatPulse& BeatPath::At(std::int64_t nowMs) const {
    const std::int64_t step = std::max<std::int64_t>(nowMs - m_startMs, 0) * kBeatStepsPerSecond / 1000;
    return m_steps[std::min(static_cast<std::size_t>(step), m_steps.size() - 1)];
}

std::vector<BeatPath::Key> BeatPath::Keys() const {
    std::vector<Key> keys;
    for (std::size_t step = 0; step < m_steps.size(); step++) {
        const double level = m_steps[step].Level();
        const bool last = step + 1 == m_steps.size();
        if (step > 0 && !last && std::abs(level - keys.back().level) < kSeen) continue;
        keys.push_back({static_cast<double>(step) * kBeatStepMs, level});
    }
    return keys;
}

}  // namespace ampify::audio
