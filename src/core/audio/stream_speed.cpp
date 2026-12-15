#include "stream_speed.hpp"

#include <algorithm>
#include <cmath>

#include "../automix/tempo_stretch.hpp"

namespace ampify::audio {

namespace {

constexpr uint32_t kHistory = 3;  // frames of the block before that the resampler reads around its first ones

// Catmull-Rom between b and c, at t from 0 to 1.
float Between(float a, float b, float c, float d, float t) {
    return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
}

}  // namespace

StreamSpeed::StreamSpeed(int sampleRate, uint32_t capacityFrames)
    : m_rate(sampleRate),
      m_capacity(capacityFrames),
      m_staging(static_cast<size_t>(capacityFrames) * 2),
      m_joined((static_cast<size_t>(capacityFrames) + kHistory) * 2),
      m_stretch(std::make_unique<automix::TempoStretch>(sampleRate)) {}

StreamSpeed::~StreamSpeed() = default;

uint32_t StreamSpeed::InputFor(uint32_t space, double speed, uint32_t most) {
    if (!(speed > 0) || !std::isfinite(speed)) return 0;
    const double wanted = std::round(static_cast<double>(space) * speed);
    return static_cast<uint32_t>(std::min(wanted, static_cast<double>(most)));
}

uint32_t StreamSpeed::OutputFor(uint32_t inFrames, double speed, uint32_t space) {
    if (!(speed > 0) || !std::isfinite(speed)) return 0;
    const double owed = static_cast<double>(inFrames) / speed + m_carry;
    const double frames = std::floor(owed);
    if (frames > space) {
        m_carry = 0;  // Windows had less room than the speed asked: the rest is not owed any more
        return space;
    }
    m_carry = owed - frames;
    return static_cast<uint32_t>(frames);
}

void StreamSpeed::Render(uint32_t inFrames, float* out, uint32_t outFrames, bool pitchFollows) {
    if (pitchFollows != m_lastFollowed) {
        if (pitchFollows) {
            std::fill_n(m_joined.begin(), kHistory * 2, 0.0f);
        } else {
            m_stretch->Reset();
        }
        m_lastFollowed = pitchFollows;
    }
    inFrames = std::min(inFrames, m_capacity);
    if (inFrames == 0) {
        std::fill_n(out, static_cast<size_t>(outFrames) * 2, 0.0f);
        return;
    }
    if (pitchFollows) {
        Resample(inFrames, out, outFrames);
    } else {
        m_stretch->Process(m_staging.data(), inFrames, out, outFrames);
    }
}

// The block read at the speed its counts give, as a record turns faster: m_joined holds the last kHistory frames of the
// block before, then this one, and the output runs two frames behind it so that each point has two frames on each side.
void StreamSpeed::Resample(uint32_t inFrames, float* out, uint32_t outFrames) {
    std::copy_n(m_staging.begin(), static_cast<size_t>(inFrames) * 2, m_joined.begin() + kHistory * 2);
    const double step = outFrames ? static_cast<double>(inFrames) / outFrames : 0;
    for (uint32_t j = 0; j < outFrames; j++) {
        const double at = 1.0 + j * step;
        const auto i = static_cast<size_t>(at);
        const auto t = static_cast<float>(at - static_cast<double>(i));
        for (size_t channel = 0; channel < 2; channel++) {
            const float* p = &m_joined[(i - 1) * 2 + channel];
            out[j * 2 + channel] = Between(p[0], p[2], p[4], p[6], t);
        }
    }
    std::copy_n(m_joined.begin() + static_cast<std::ptrdiff_t>(inFrames) * 2, kHistory * 2, m_joined.begin());
}

void StreamSpeed::Reset() {
    std::fill_n(m_joined.begin(), kHistory * 2, 0.0f);
    m_stretch->Reset();
    m_carry = 0;
}

}  // namespace ampify::audio
