#include "stream_speed.hpp"

#include <algorithm>
#include <cmath>

#include "../automix/tempo_stretch.hpp"
#include "k_weighting.hpp"

namespace ampify::audio {

namespace {

constexpr double kCrossingSeconds = 0.03;  // from the stretcher to Apple's own frames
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
      m_stretch(std::make_unique<automix::TempoStretch>(sampleRate)),
      m_past((static_cast<size_t>(m_stretch->Latency()) + 2 * static_cast<size_t>(capacityFrames)) * 2),
      m_crossing(static_cast<uint32_t>(kCrossingSeconds * sampleRate)) {}

StreamSpeed::~StreamSpeed() = default;

uint32_t StreamSpeed::InputFor(uint32_t space, double speed, uint32_t most) {
    if (!(speed > 0) || !std::isfinite(speed)) return 0;
    const double wanted = std::round(static_cast<double>(space) * speed);
    return static_cast<uint32_t>(std::min(wanted, static_cast<double>(most)));
}

uint32_t StreamSpeed::InputNow(uint32_t space, double speed, uint32_t most) const {
    if (!m_leaving) return InputFor(space, speed, most);
    if (!Draining()) return std::min(space, most);
    const uint32_t half = space / 2;
    return std::min(m_held > space - half ? half : space - static_cast<uint32_t>(m_held), most);
}

uint32_t StreamSpeed::OutputFor(uint32_t inFrames, double speed, uint32_t space) {
    if (m_leaving) {
        const size_t there = Draining() ? m_held + inFrames : inFrames;
        return static_cast<uint32_t>(std::min<size_t>(there, space));
    }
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

void StreamSpeed::Straighten() {
    if (m_leaving || m_lastFollowed) return;
    m_leaving = true;
    m_crossed = 0;
    m_held = static_cast<size_t>(std::min<uint64_t>(m_kept, static_cast<uint64_t>(m_stretch->Latency())));
}

double StreamSpeed::Held(double speed) const {
    const double frames = m_leaving ? static_cast<double>(m_held)
                                    : m_stretch->InputLatency() + m_stretch->OutputLatency() * speed;
    return frames / m_rate;
}

// Adds the block to the ring.
void StreamSpeed::Keep(uint32_t inFrames) {
    const size_t size = m_past.size() / 2;
    for (uint32_t i = 0; i < inFrames; i++) {
        const size_t at = static_cast<size_t>((m_kept + i) % size) * 2;
        m_past[at] = m_staging[i * 2];
        m_past[at + 1] = m_staging[i * 2 + 1];
    }
    m_kept += inFrames;
}

void StreamSpeed::RenderHeld(uint32_t inFrames, float* out, uint32_t outFrames) {
    const bool crossing = m_crossed < m_crossing;
    if (crossing) m_stretch->Process(m_staging.data(), inFrames, out, outFrames);
    m_held += inFrames;
    const size_t size = m_past.size() / 2;
    for (uint32_t j = 0; j < outFrames; j++) {
        const size_t at = static_cast<size_t>((m_kept - m_held) % size) * 2;
        const float apples = crossing ? std::min(1.0f, static_cast<float>(m_crossed + j + 1) / m_crossing) : 1.0f;
        for (size_t channel = 0; channel < 2; channel++) {
            float& sample = out[j * 2 + channel];
            const float held = m_held ? m_past[at + channel] : 0.0f;
            sample = crossing ? sample + (held - sample) * apples : held;
        }
        if (m_held) m_held--;
    }
    if (crossing) m_crossed += outFrames;
}

void StreamSpeed::Render(uint32_t inFrames, float* out, uint32_t outFrames, bool pitchFollows) {
    inFrames = std::min(inFrames, m_capacity);
    // A NaN of Apple's would stay in the stretcher for good.
    for (size_t i = 0; i < static_cast<size_t>(inFrames) * 2; i++) {
        m_staging[i] = static_cast<float>(MeasuredSample(m_staging[i]));
    }
    if (m_leaving) {
        Keep(inFrames);
        return RenderHeld(inFrames, out, outFrames);
    }
    if (pitchFollows != m_lastFollowed) {
        if (pitchFollows) {
            std::fill_n(m_joined.begin(), kHistory * 2, 0.0f);
        } else {
            m_stretch->Reset();
        }
        m_lastFollowed = pitchFollows;
    }
    if (inFrames == 0) {
        std::fill_n(out, static_cast<size_t>(outFrames) * 2, 0.0f);
        return;
    }
    if (pitchFollows) {
        Resample(inFrames, out, outFrames);
    } else {
        Keep(inFrames);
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
    m_kept = 0;
    m_held = 0;
    m_leaving = false;
    m_crossed = 0;
}

StreamSpeed* StreamSpeeds::For(int sampleRate, uint32_t bufferFrames) {
    if (sampleRate <= 0 || bufferFrames == 0) return nullptr;
    for (const auto& made : m_made) {
        if (made->SampleRate() == sampleRate && made->Capacity() >= bufferFrames) return made.get();
    }
    return m_made.emplace_back(std::make_unique<StreamSpeed>(sampleRate, bufferFrames)).get();
}

}  // namespace ampify::audio
