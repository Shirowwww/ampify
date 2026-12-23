#include "object_voice.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampify::sing {

namespace {

constexpr float kSilent = 1e-7f;
constexpr float kNoPower = 1e-12f;
constexpr float kOverlap = 1.5f;  // squared Hann windows a quarter apart add up to this everywhere

bool Silent(const std::vector<float>& samples) {
    return std::all_of(samples.begin(), samples.end(), [](float s) { return std::fabs(s) < kSilent; });
}

void Shift(std::vector<float>& samples) {
    std::copy(samples.begin() + ObjectVoice::kHop, samples.end(), samples.begin());
    std::fill(samples.end() - ObjectVoice::kHop, samples.end(), 0.0f);
}

float ShareOf(float music, float voice) {
    const float all = music + voice;
    return all > kNoPower ? voice / all : 0.0f;
}

float Square(float value) { return value * value; }

}  // namespace

ObjectVoice::ObjectVoice(size_t objects)
    : m_objects(objects), m_fft(RealFft::Make(kSize)), m_hann(kSize), m_windowed(kSize), m_bins(kSize / 2),
      m_share(kSize / 2) {
    for (size_t i = 0; i < kSize; i++) {
        m_hann[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / kSize));
    }
    m_in.assign(objects, std::vector<float>(kSize, 0.0f));
    m_out.assign(objects, std::vector<float>(kSize, 0.0f));
    for (int side = 0; side < 2; side++) {
        m_fold[side].assign(kSize, 0.0f);
        m_vocals[side].assign(kSize, 0.0f);
        m_foldBins[side].resize(kSize / 2);
        m_vocalBins[side].resize(kSize / 2);
    }
}

void ObjectVoice::Reset() {
    for (auto* set : {&m_in, &m_out}) {
        for (std::vector<float>& samples : *set) std::fill(samples.begin(), samples.end(), 0.0f);
    }
    for (int side = 0; side < 2; side++) {
        std::fill(m_fold[side].begin(), m_fold[side].end(), 0.0f);
        std::fill(m_vocals[side].begin(), m_vocals[side].end(), 0.0f);
    }
    m_at = 0;
}

void ObjectVoice::Process(const float* objects, const float* fold, const float* vocals, size_t frames, float* voices) {
    while (frames > 0) {
        const size_t count = std::min(frames, kHop - m_at);
        const size_t open = kSize - kHop + m_at;
        for (size_t o = 0; o < m_objects; o++) {
            for (size_t i = 0; i < count; i++) {
                m_in[o][open + i] = objects[i * m_objects + o];
                voices[i * m_objects + o] = m_out[o][m_at + i];
            }
        }
        for (size_t side = 0; side < 2; side++) {
            for (size_t i = 0; i < count; i++) {
                m_fold[side][open + i] = fold[i * 2 + side];
                m_vocals[side][open + i] = vocals[i * 2 + side];
            }
        }
        m_at += count;
        if (m_at == kHop) {
            Window();
            m_at = 0;
        }
        objects += count * m_objects;
        voices += count * m_objects;
        fold += count * 2;
        vocals += count * 2;
        frames -= count;
    }
}

void ObjectVoice::Transform(const std::vector<float>& time, Bins& bins) {
    for (size_t i = 0; i < kSize; i++) m_windowed[i] = time[i] * m_hann[i];
    m_fft->Forward(m_windowed.data(), bins.data());
}

// The voice's share of the fold's power, both sides together: a mask of each side alone would move the picture.
void ObjectVoice::Share() {
    for (int side = 0; side < 2; side++) {
        Transform(m_fold[side], m_foldBins[side]);
        Transform(m_vocals[side], m_vocalBins[side]);
    }
    const auto share = [&](size_t bin, auto power) {
        const float music = power(m_foldBins[0][bin] - m_vocalBins[0][bin]) +
                            power(m_foldBins[1][bin] - m_vocalBins[1][bin]);
        return ShareOf(music, power(m_vocalBins[0][bin]) + power(m_vocalBins[1][bin]));
    };
    for (size_t bin = 1; bin < m_share.size(); bin++) {
        m_share[bin] = share(bin, [](std::complex<float> v) { return Square(v.real()) + Square(v.imag()); });
    }
    m_share[0] = share(0, [](std::complex<float> v) { return Square(v.real()); });
    m_nyquistShare = share(0, [](std::complex<float> v) { return Square(v.imag()); });
}

// A hop came in: the voices of the whole last window are added, and the oldest hop of them is finished.
void ObjectVoice::Window() {
    const bool voice = !Silent(m_vocals[0]) || !Silent(m_vocals[1]);
    if (voice) Share();
    constexpr float kScale = 1.0f / (static_cast<float>(kSize) * kOverlap);
    for (size_t o = 0; o < m_objects; o++) {
        Shift(m_out[o]);
        if (voice && !Silent(m_in[o])) {
            Transform(m_in[o], m_bins);
            m_bins[0] = {m_bins[0].real() * m_share[0], m_bins[0].imag() * m_nyquistShare};
            for (size_t bin = 1; bin < m_bins.size(); bin++) m_bins[bin] *= m_share[bin];
            m_fft->Inverse(m_bins.data(), m_windowed.data());
            for (size_t i = 0; i < kSize; i++) m_out[o][i] += m_windowed[i] * m_hann[i] * kScale;
        }
        Shift(m_in[o]);
    }
    for (int side = 0; side < 2; side++) {
        Shift(m_fold[side]);
        Shift(m_vocals[side]);
    }
}

}  // namespace ampify::sing
