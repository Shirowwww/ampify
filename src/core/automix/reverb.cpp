#include "reverb.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::automix {

namespace {

// The lines' lengths in frames at 48 kHz, 50 to 900 ms.
constexpr std::array<int, Reverb::kLines> kLengths{2411, 2909,  3607,  4201,  5209,  6247,  7901,  8887,
                                                   11503, 14249, 15473, 19121, 23201, 29867, 33809, 43201};
constexpr double kLengthsRate = 48000;
constexpr double kLevel = 0.0505;   // of each line in what is heard
constexpr double kDust = 1e-15;     // under this a line's sound is zeroed: never denormals
constexpr double kInaudible = 1e-7;  // -140 dB

// -1 where `i` has an odd number of bits set.
constexpr double Parity(size_t i) {
    double sign = 1;
    for (; i; i &= i - 1) sign = -sign;
    return sign;
}

// Each value becomes a quarter of the sum of all, with the signs of (-1)^popcount(i | j): Sylvester's Hadamard matrix
// with the parity of the row and of the column. A quarter keeps the energy.
void Mix(std::array<double, Reverb::kLines>& v) {
    static constexpr auto kSigns = [] {
        std::array<double, Reverb::kLines> signs{};
        for (size_t i = 0; i < signs.size(); i++) signs[i] = Parity(i);
        return signs;
    }();
    for (size_t i = 0; i < v.size(); i++) v[i] *= kSigns[i];
    for (size_t half = 1; half < v.size(); half *= 2) {
        for (size_t i = 0; i < v.size(); i += 2 * half) {
            for (size_t j = i; j < i + half; j++) {
                const double a = v[j], b = v[j + half];
                v[j] = a + b;
                v[j + half] = a - b;
            }
        }
    }
    for (size_t i = 0; i < v.size(); i++) v[i] *= 0.25 * kSigns[i];
}

}  // namespace

Reverb::Reverb(int sampleRate) {
    if (sampleRate <= 0) return;
    size_t total = 0;
    for (size_t i = 0; i < kLines; i++) {
        const double frames = std::round(kLengths[i] * (sampleRate / kLengthsRate));
        Line& line = m_lines[i];
        line.start = total;
        line.length = std::max<size_t>(1, static_cast<size_t>(frames));
        line.gain = std::pow(10.0, -3 * frames / sampleRate / kDecaySeconds);
        total += line.length;
        m_longest = std::max(m_longest, line.length);
    }
    m_store.resize(total);
    m_quiet = m_longest;
}

bool Reverb::Run(float* samples, size_t frames, double sendFrom, double sendTo) {
    if (Empty() || frames == 0) return false;
    const bool sent = sendFrom > 0 || sendTo > 0;
    if (!sent && m_quiet >= m_longest) return false;  // nothing in, nothing left in any line
    bool sounding = false;
    std::array<double, kLines> v;
    for (size_t i = 0; i < frames; i++) {
        const double send = sendFrom + (sendTo - sendFrom) * static_cast<double>(i) / static_cast<double>(frames);
        const double in = (static_cast<double>(samples[i * 2]) + samples[i * 2 + 1]) * send;
        double left = 0, right = 0, most = std::abs(in);
        for (size_t n = 0; n < kLines; n++) {
            const Line& line = m_lines[n];
            v[n] = m_store[line.start + line.at] * line.gain;
            most = std::max(most, std::abs(v[n]));
            left += n & 1 ? v[n] : -v[n];
            right += n & 2 ? v[n] : -v[n];
        }
        Mix(v);
        for (size_t n = 0; n < kLines; n++) {
            Line& line = m_lines[n];
            const double fed = v[n] + in;
            m_store[line.start + line.at] = std::abs(fed) < kDust ? 0.0f : static_cast<float>(fed);
            if (++line.at == line.length) line.at = 0;
        }
        samples[i * 2] += static_cast<float>(left * kLevel);
        samples[i * 2 + 1] += static_cast<float>(right * kLevel);
        const bool quiet = most < kInaudible;
        m_quiet = quiet ? m_quiet + 1 : 0;
        sounding = sounding || !quiet;
    }
    return sounding;
}

}  // namespace ampify::automix
