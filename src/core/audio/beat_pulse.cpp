#include "beat_pulse.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ampify::audio {

namespace {

constexpr float kQuietest = -60.0f;      // dB: below this for the loudest band, nothing is a hit
constexpr float kRange = 42.0f;          // dB under the loudest band that count
constexpr float kLoudestFall = 4.0f;     // dB a second
constexpr double kBassShare = 0.3;       // of the bands, from the lowest: up to about 260 Hz of the analysis' 16
constexpr double kOtherWeight = 0.35;    // the other bands, against 1 for the bass
constexpr double kUsualSeconds = 1.0;    // time constants of the usual rise, and of the strongest one's fall
constexpr double kStrongSeconds = 4.0;
constexpr double kStandsOut = 1.6;       // a hit rises this many times the usual rise...
constexpr double kLeastRise = 1.5;       // ...and this many dB more
constexpr double kLeastGap = 0.24;       // seconds between two hits: 250 a minute at most
constexpr double kLowestPulse = 0.4;     // a hit always shows
constexpr double kUpSeconds = 0.05;
constexpr double kDownSeconds = 0.16;    // time constant
constexpr double kRest = 0.01;           // below this the pulse is over

}  // namespace

void BeatPulse::Hear(const std::vector<float>& bandsDb) {
    const float loudest = *std::max_element(bandsDb.begin(), bandsDb.end());
    m_loudest = std::max({loudest, m_loudest - kLoudestFall * static_cast<float>(m_sinceFrame), kQuietest});
    const float floor = m_loudest - kRange;
    const size_t bass = std::max<size_t>(1, static_cast<size_t>(std::lround(bandsDb.size() * kBassShare)));
    const bool known = m_previous.size() == bandsDb.size();
    double rise = 0, weights = 0;
    for (size_t i = 0; i < bandsDb.size(); i++) {
        const double weight = i < bass ? 1.0 : kOtherWeight;
        weights += weight;
        if (known) rise += weight * std::max(0.0f, std::max(bandsDb[i], floor) - std::max(m_previous[i], floor));
    }
    rise /= weights;
    m_previous = bandsDb;
    if (!known) return;

    const bool hit = loudest > kQuietest && m_sinceHit >= kLeastGap && rise > m_usualRise * kStandsOut + kLeastRise;
    m_strongRise = std::max(rise, m_strongRise * std::exp(-m_sinceFrame / kStrongSeconds));
    m_usualRise += (rise - m_usualRise) * (1 - std::exp(-m_sinceFrame / kUsualSeconds));
    if (!hit) return;
    m_top = std::max(kLowestPulse, rise / m_strongRise);
    m_sinceHit = 0;
}

double BeatPulse::Update(const std::vector<float>* bandsDb, std::uint64_t frame, double elapsedSeconds) {
    const double dt = std::clamp(elapsedSeconds, 0.0, 0.5);
    m_sinceFrame += dt;
    m_sinceHit += dt;
    if (!bandsDb || bandsDb->empty()) {
        m_previous.clear();  // the sound coming back is not a hit
        m_top = 0;
    } else if (frame != m_frame) {
        m_frame = frame;
        Hear(*bandsDb);
        m_sinceFrame = 0;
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
