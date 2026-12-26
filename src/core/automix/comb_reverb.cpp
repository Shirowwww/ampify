#include "comb_reverb.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ampify::automix {

namespace {

constexpr double kDust = 1e-15;  // under this a sound is zeroed: never denormals
constexpr double kSpreadGain = 0.7;

// The first reflections, left and right: how loud.
constexpr std::array<std::array<double, CombReverb::kReflections>, 2> kReflected{
    {{0.999745, 0.76379, 0.445863, 0.409091, 0.300307}, {0.828141, 0.445863, 0.409091, 0.304137, 0.29571}}};

// Lengths in frames, and filters by their poles and zeros, at the two rates music comes in: they are not quite the
// same times and tones at both. Any other rate goes by the nearer one below it, twice 44.1 kHz by 44.1.
struct Tuning {
    double rate;
    std::array<std::array<int, CombReverb::kReflections>, 2> reflections;
    int wait;  // before the combs
    std::array<int, CombReverb::kCombs> combs;
    std::array<std::array<int, CombReverb::kAllPasses>, 2> spread;
    // A high-pass and a low-pass twice; for the combs a dip as well.
    double earlyLevel, earlyHighPole, earlyLowPoles[2];
    double lateLevel, lateHighPole, lateLowPole;
    std::complex<double> dipPole, dipZero;
};
const std::array<Tuning, 2> kTunings{{
    {44100,
     {{{794, 1523, 3305, 3639, 4961}, {1294, 3307, 3641, 4897, 5028}}},
     795,
     {3076, 3412, 3751, 4163, 4461, 5264, 5698},
     {{{82, 488, 758, 1559}, {82, 479, 762, 1615}}},
     0.01466975, 0.96500059, {0.27064518, 0.26403435},
     0.0022939, 0.98409459, 0.26648917,
     {0.8696382, 0.05333003}, {0.91102801, 0.04244316}},
    {48000,
     {{{865, 1659, 3599, 3963, 5402}, {1410, 3601, 3964, 5332, 5474}}},
     866,
     {3348, 3713, 4083, 4531, 4855, 5729, 6202},
     {{{90, 531, 825, 1697}, {89, 522, 830, 1758}}},
     0.01305333, 0.96779903, {0.31259631, 0.30615078},
     0.00204627519, 0.98538786768, 0.30862460803,
     {0.87940593553, 0.04897975877}, {0.91778839161, 0.03814553685}},
}};

const Tuning& TuningFor(int rate) { return kTunings[rate % 11025 == 0 ? 0 : 1]; }

}  // namespace

double CombReverb::Section::Run(double in) {
    const double out = b0 * in + s1;
    s1 = b1 * in - a1 * out + s2;
    s2 = b2 * in - a2 * out;
    if (std::abs(s1) < kDust) s1 = 0;
    if (std::abs(s2) < kDust) s2 = 0;
    return out;
}

CombReverb::CombReverb(int sampleRate) : m_rate(sampleRate) {
    if (sampleRate <= 0) {
        m_rate = 0;
        return;
    }
    const Tuning& tuning = TuningFor(sampleRate);
    const double scale = sampleRate / tuning.rate;
    size_t total = 0;
    auto place = [&](Line& line, double frames) {
        line.start = total;
        line.length = std::max<size_t>(2, static_cast<size_t>(std::llround(frames * scale)));
        total += line.length;
    };
    for (size_t side = 0; side < 2; side++) {
        for (size_t i = 0; i < CombReverb::kReflections; i++) {
            m_taps[side][i] = static_cast<size_t>(std::llround(tuning.reflections[side][i] * scale));
        }
        place(m_reflected[side], tuning.reflections[side].back() + 1);
        for (size_t i = 0; i < kAllPasses; i++) place(m_spread[side][i], tuning.spread[side][i]);
    }
    place(m_wait, tuning.wait);
    for (size_t i = 0; i < kCombs; i++) place(m_combs[i], tuning.combs[i] + 1);  // one more: the mean of two frames
    m_store.resize(total);

    // A pole keeps its frequency at another rate; the level stays that of the middle of the band.
    auto moved = [&](std::complex<double> pole) { return std::pow(pole, 1 / scale); };
    auto level = [&](double pole) { return (1 - std::real(moved(pole))) / (1 - pole); };
    for (auto& early : m_early) {
        const double high = std::real(moved(tuning.earlyHighPole));
        const double low0 = std::real(moved(tuning.earlyLowPoles[0])), low1 = std::real(moved(tuning.earlyLowPoles[1]));
        const double gain = tuning.earlyLevel * level(tuning.earlyLowPoles[0]) * level(tuning.earlyLowPoles[1]);
        early[0] = Section{gain, 0, -gain, -(high + low0), high * low0};
        early[1] = Section{1, 1, 0, -low1, 0};
    }
    const double high = std::real(moved(tuning.lateHighPole)), low = std::real(moved(tuning.lateLowPole));
    const double gain = tuning.lateLevel * level(tuning.lateLowPole) * level(tuning.lateLowPole);
    const std::complex<double> pole = moved(tuning.dipPole), zero = moved(tuning.dipZero);
    m_late[0] = Section{gain, 0, -gain, -(high + low), high * low};
    m_late[1] = Section{1, 2, 1, -low, 0};
    m_late[2] = Section{1, -2 * zero.real(), std::norm(zero), -2 * pole.real(), std::norm(pole)};
    m_late[3] = Section{1, 1, 0, 0, 0};
    SetTime(1);
}

void CombReverb::SetTime(double seconds) {
    if (Empty() || !(seconds > 0)) return;
    for (Line& comb : m_combs) comb.gain = std::pow(10.0, -3 * static_cast<double>(comb.length - 1) / m_rate / seconds);
}

void CombReverb::Clear() {
    std::fill(m_store.begin(), m_store.end(), 0.0);
    auto rest = [](Section& section) { section.s1 = section.s2 = 0; };
    for (auto& early : m_early) std::for_each(early.begin(), early.end(), rest);
    std::for_each(m_late.begin(), m_late.end(), rest);
}

// What was written `back` frames ago, 1 to its length.
double& CombReverb::Past(const Line& line, size_t back) {
    return m_store[line.start + (line.at >= back ? line.at - back : line.at + line.length - back)];
}

void CombReverb::Run(double left, double right, double& outLeft, double& outRight) {
    outLeft = outRight = 0;
    if (Empty()) return;
    auto write = [&](Line& line, double value) {
        m_store[line.start + line.at] = std::abs(value) < kDust ? 0 : value;
        if (++line.at == line.length) line.at = 0;
    };
    double out[2] = {0, 0};
    const double in[2] = {left, right};
    for (size_t side = 0; side < 2; side++) {
        double sound = in[side];
        for (Section& section : m_early[side]) sound = section.Run(sound);
        for (size_t i = 0; i < m_taps[side].size(); i++) {
            out[side] += Past(m_reflected[side], m_taps[side][i]) * kReflected[side][i];
        }
        write(m_reflected[side], sound);
    }
    double late = left + right;
    for (Section& section : m_late) late = section.Run(late);
    const double waited = Past(m_wait, m_wait.length);
    write(m_wait, late);
    double sum = 0;
    for (Line& comb : m_combs) {
        const double end = Past(comb, comb.length - 1);
        sum += comb.gain * end;
        write(comb, waited + comb.gain * 0.5 * (end + Past(comb, comb.length)));
    }
    for (size_t side = 0; side < 2; side++) {
        double sound = sum;
        for (Line& pass : m_spread[side]) {  // y = g x - x[-d] + g y[-d], with one line
            const double held = Past(pass, pass.length);
            const double kept = sound + kSpreadGain * held;
            write(pass, kept);
            sound = kSpreadGain * kept - held;
        }
        out[side] += sound;
    }
    outLeft = out[0];
    outRight = out[1];
}

}  // namespace ampify::automix
