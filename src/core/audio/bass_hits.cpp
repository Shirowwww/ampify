#include "bass_hits.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampify::audio {

namespace {

constexpr double kStepSeconds = 0.01;
constexpr double kSplitHz = 60;
constexpr double kHighestHz = 140;
constexpr double kSubWeight = 0.5;      // a rise of the sub, against 1 for the kick's band
constexpr double kFall = 0.35;          // of the way down in a step: a level goes up at once and falls slower
constexpr double kUsualSeconds = 1.0;   // time constants of the usual rise, and of the strongest one's fall
constexpr double kStrongSeconds = 5.0;
constexpr double kStandsOut = 1.6;      // a hit rises this many times the usual rise...
constexpr double kStrongShare = 0.3;    // ...and this share of the strongest more
constexpr double kLevelShare = 0.1;     // and at least this share of the bass playing
constexpr double kQuietest = 0.002;     // linear: below it, nothing is a hit
constexpr double kLeastGap = 0.2;       // seconds between two hits
constexpr double kButterworth = 0.7071;

std::array<double, 5> Coefficients(bool low, double hz, double rate) {
    const double w = 2 * std::numbers::pi * hz / rate;
    const double cosine = std::cos(w), alpha = std::sin(w) / (2 * kButterworth), a0 = 1 + alpha;
    const double edge = low ? 1 - cosine : 1 + cosine;
    return {edge / 2 / a0, (low ? edge : -edge) / a0, edge / 2 / a0, -2 * cosine / a0, (1 - alpha) / a0};
}

}  // namespace

double BassHits::Section::Run(double x) {
    const double y = c[0] * x + z[0];
    z[0] = c[1] * x - c[3] * y + z[1];
    z[1] = c[2] * x - c[4] * y;
    return y;
}

void BassHits::Restart(double sampleRate) {
    const std::uint64_t count = m_last.count;
    *this = BassHits();
    m_last.count = count;
    m_rate = sampleRate;
    m_step = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(sampleRate * kStepSeconds)));
    m_sub.used = 2;
    for (std::size_t i = 0; i < 2; i++) m_sub.sections[i].c = Coefficients(true, kSplitHz, sampleRate);
    m_kick.used = 4;
    for (std::size_t i = 0; i < 4; i++) {
        m_kick.sections[i].c = i < 2 ? Coefficients(true, kHighestHz, sampleRate) : Coefficients(false, kSplitHz, sampleRate);
    }
}

void BassHits::Push(float sample) {
    if (m_step == 0 || !std::isfinite(sample)) return;  // one bad sample would stay in the filters for good
    for (Band* band : {&m_sub, &m_kick}) {
        double value = sample;
        for (std::size_t i = 0; i < band->used; i++) value = band->sections[i].Run(value);
        band->sum += value * value;
    }
    if (++m_filled < m_step) return;
    m_filled = 0;
    m_steps++;
    Step();
}

void BassHits::Step() {
    double rise = 0, loudest = 0;
    for (Band* band : {&m_sub, &m_kick}) {
        const double now = std::sqrt(band->sum / static_cast<double>(m_step));
        band->sum = 0;
        band->level = now > band->level ? now : band->level + (now - band->level) * kFall;
        const double lowest = *std::min_element(band->before.begin(), band->before.end());
        rise += (band == &m_sub ? kSubWeight : 1.0) * std::max(0.0, band->level - lowest);
        loudest = std::max(loudest, band->level);
        band->before[m_steps % kLook] = band->level;
    }
    m_since += kStepSeconds;
    m_strong = std::max(rise, m_strong * std::exp(-kStepSeconds / kStrongSeconds));
    const bool hit = loudest > kQuietest && m_since >= kLeastGap && rise > kLevelShare * loudest &&
                     rise > m_usual * kStandsOut + m_strong * kStrongShare;
    m_usual += (rise - m_usual) * (1 - std::exp(-kStepSeconds / kUsualSeconds));
    if (!hit) return;
    m_since = 0;
    m_last = {m_last.count + 1, static_cast<float>(rise / m_strong), static_cast<double>(m_steps * m_step) / m_rate};
}

}  // namespace ampify::audio
