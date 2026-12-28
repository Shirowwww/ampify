#include "mix_deck.hpp"

#include <algorithm>
#include <bit>
#include <complex>
#include <memory>
#include <numbers>
#include <numeric>
#include <ranges>

#include "../audio/equalizer.hpp"
#include "../audio/k_weighting.hpp"
#include "../sing/real_fft.hpp"
#include "tempo_stretch.hpp"

namespace ampify::automix {

namespace {

constexpr double kHistorySeconds = 1.0;
constexpr double kWindowSeconds = 0.25;  // of Apple's sound, looked for in the second player's
constexpr double kSearchSeconds = 0.4;   // on each side of where the clocks say it is
constexpr int kCoarseRate = 12000;       // the search runs on mono at about this rate, then at the stream's
// Apple's own sound in the second player's, read between frames where it lies (Between), matches at 0.99 and more; a
// beat's next bar can match at 0.8 and more (0.807 seen on 20/11/2026, 0.29 s off and 1.5 dB under): below this, not
// the same sound.
constexpr double kMinMatch = 0.95;
constexpr int kBetweenTaps = 16;         // frames on each side of a point read between two frames
constexpr int kBetweenSteps = 8;         // points looked at from one frame to the next
// The copy is compared with Apple's sound under 2.5 kHz in a 96 kHz stream, and as far under the top of any other: the
// fraction of a frame between two players weighs the same at every rate (at 48 kHz under 2.5 kHz, half a frame
// measured -15 dB on bright music where 96 kHz gave -21, and good mixes were called off, issue #15).
constexpr double kMeasureHz = 2500;
constexpr double kMeasureRate = 96000;
constexpr double kQuiet = 1e-8;          // mean square under which there is nothing to recognise
constexpr size_t kChunk = 256;           // frames mixed at once: curves and speed move in steps this long
constexpr double kWarmSeconds = 0.5;     // the stretch runs this long at normal speed before it is heard
constexpr double kBlendSeconds = 0.05;   // then replaces the plain copy within this
constexpr double kNudgeSeconds = 1;      // a nudge sets A back over this long: 3 % slower for 30 ms
constexpr double kMostNudge = 0.25;      // seconds a nudge may move A: further, the stretch would read backwards
constexpr double kLowHz = 150;           // the shelf that takes a song's bass away
constexpr double kLowFloor = 0.0316;     // -30 dB: "no lows"
// The sweeps: A's high-pass from 20 Hz (amount 0) to 2 kHz (1), B's low-pass from 20 kHz down to 400 Hz, evenly
// spaced in pitch, without a resonant peak.
constexpr double kHighPassOpen = 20, kHighPassShut = 2000;
constexpr double kLowPassOpen = 20000, kLowPassShut = 400;
constexpr double kSweepQ = 0.7071;
constexpr double kPassQ = 1;  // the curves' filters: 0 dB at the cutoff, as Apple's are
// The crossover: B's high-pass from 2 Hz to 16 kHz, A's low-pass from 20 kHz down to 30 Hz, each a four-pole
// Butterworth filter (two stages), whose low-pass and high-pass at one cutoff add up to the power of what goes in.
// B's opens far under the bass: at 20 Hz it still shifted a 40 Hz note by nearly 80 degrees, a thump as it let go.
constexpr double kThinOpen = 2, kThinShut = 16000;
constexpr double kMuffleOpen = 20000, kMuffleShut = 30;
constexpr double kStageQ[2] = {0.5412, 1.3066};
constexpr double kEchoLowPassHz = 5000;  // in the echo's loop: each repeat a little darker
constexpr double kEchoHighPassHz = 300;  // and a little thinner, out of B's bass
constexpr double kSilent = 1e-6;         // a sample under this is silence
constexpr double kDust = 1e-15;          // the echo's state under this is zeroed: it fades forever, never to denormals
constexpr double kLoopSeamSeconds = 0.02;
constexpr double kMeasureSeconds = 0.25;
// The copy a frame away must come this much nearer Apple's sound (half a decibel) for the deck to move there: half a
// frame off, both are as near and the deck stays. The copy a frame the other way must then be this much further (3 dB):
// a slide makes the error grow with the square of the distance, so it is far more.
constexpr double kSlideMargin = 0.9;
constexpr double kSlideFar = 2;
constexpr double kMaxSpeed = 1.5;
constexpr double kMaxPadSeconds = 0.2;   // of empty frames at the start of a stream: more is the song's own silence
constexpr double kGainSeconds = 0.02;   // new gains are reached this far ahead of what both streams have written
// Of the gains: up to 0.8 s given ahead (thirty points for most plans, some two hundred for one with every key and
// curve there), and what is behind them, for streams 20 ms apart.
constexpr size_t kCurvePoints = 512;
// A stream's first blocks are written before Windows takes anything: they say nothing of how it is taken.
constexpr std::uint64_t kPreRollBlocks = 8;

// The error of a match read off the FFT, against the whole of what is searched: some fifty times what was seen. A
// window under that share of the whole's power is too quiet for the FFT to tell anything of it.
constexpr double kFftError = 1e-4;
constexpr double kLeastPower = 1e-12;

struct Match {
    size_t offset = 0;  // where in the area the reference starts
    double match = 0;
    double scale = 1;
};

double Dot(const float* a, const float* b, size_t count) {
    double sum = 0;
    for (size_t i = 0; i < count; i++) sum += static_cast<double>(a[i]) * b[i];
    return sum;
}

std::vector<float> Thinned(const std::vector<float>& samples, size_t by) {
    std::vector<float> out(samples.size() / by);
    for (size_t i = 0; i < out.size(); i++) {
        float sum = 0;
        for (size_t k = 0; k < by; k++) sum += samples[i * by + k];
        out[i] = sum / static_cast<float>(by);
    }
    return out;
}

// The offset among `offsets`, in rising order, where `ref` lies best in `area`, by normalised correlation.
template <typename Offsets>
Match BestOffset(const std::vector<float>& ref, const std::vector<float>& area, const Offsets& offsets) {
    Match best;
    best.match = -1;
    const double refPower = Dot(ref.data(), ref.data(), ref.size());
    for (const size_t offset : offsets) {
        const float* at = area.data() + offset;
        const double power = Dot(at, at, ref.size());
        if (power <= 0 || refPower <= 0) continue;
        const double dot = Dot(ref.data(), at, ref.size());
        const double match = dot / std::sqrt(refPower * power);
        if (match > best.match) best = {offset, match, dot / power};
    }
    return best;
}

// `ref` against every offset of `area` at once, times the FFT's size.
std::vector<float> Correlation(const std::vector<float>& ref, const std::vector<float>& area) {
    const size_t size = std::bit_ceil(std::max<size_t>(area.size(), 16));
    const std::unique_ptr<sing::RealFft> fft = sing::RealFft::Make(size);
    std::vector<float> time(size, 0.0f);
    std::vector<std::complex<float>> refBins(size / 2), bins(size / 2);
    std::copy(ref.begin(), ref.end(), time.begin());
    fft->Forward(time.data(), refBins.data());
    std::fill(time.begin(), time.end(), 0.0f);
    std::copy(area.begin(), area.end(), time.begin());
    fft->Forward(time.data(), bins.data());
    bins[0] = {bins[0].real() * refBins[0].real(), bins[0].imag() * refBins[0].imag()};  // the DC and the Nyquist
    for (size_t k = 1; k < bins.size(); k++) bins[k] *= std::conj(refBins[k]);
    fft->Inverse(bins.data(), time.data());
    return time;
}

// The offsets of `area` that can be the best one for `ref`: the FFT gives each match within an error that grows as the
// sound there is quieter than the whole, and only those that may reach the best are left for BestOffset to weigh.
std::vector<size_t> LikelyOffsets(const std::vector<float>& ref, const std::vector<float>& area) {
    const std::vector<float> dots = Correlation(ref, area);
    const double size = static_cast<double>(dots.size());
    std::vector<double> energy(area.size() + 1, 0.0);
    for (size_t i = 0; i < area.size(); i++) energy[i + 1] = energy[i] + static_cast<double>(area[i]) * area[i];
    const double refPower = Dot(ref.data(), ref.data(), ref.size());
    const size_t count = area.size() - ref.size() + 1;
    std::vector<double> highest(count);
    double sure = -1;
    for (size_t offset = 0; offset < count; offset++) {
        const double power = std::max(energy[offset + ref.size()] - energy[offset], energy.back() * kLeastPower);
        const double match = dots[offset] / size / std::sqrt(refPower * power);
        const double error = kFftError * std::sqrt(energy.back() / power);
        highest[offset] = match + error;
        sure = std::max(sure, match - error);
    }
    std::vector<size_t> likely;
    for (size_t offset = 0; offset < count; offset++) {
        if (!(highest[offset] < sure)) likely.push_back(offset);
    }
    return likely;
}

// `area` from `offset` on, read `shift` frames later (at most half a frame either way): the sound between its frames,
// by a Hann-windowed sinc whose gains add up to 1.
void ReadBetween(const std::vector<float>& area, size_t offset, double shift, std::vector<float>& out) {
    std::array<double, 2 * kBetweenTaps> weights{};
    double sum = 0;
    for (int m = -kBetweenTaps + 1; m <= kBetweenTaps; m++) {
        const double u = shift - m;
        const double sinc = u == 0 ? 1 : std::sin(std::numbers::pi * u) / (std::numbers::pi * u);
        const double window = 0.5 * (1 + std::cos(std::numbers::pi * u / (kBetweenTaps + 1)));
        weights[static_cast<size_t>(m + kBetweenTaps - 1)] = sinc * window;
        sum += sinc * window;
    }
    for (double& weight : weights) weight /= sum;
    for (size_t n = 0; n < out.size(); n++) {
        const float* at = area.data() + offset + n - (kBetweenTaps - 1);
        double value = 0;
        for (size_t k = 0; k < weights.size(); k++) value += weights[k] * at[k];
        out[n] = static_cast<float>(value);
    }
}

// Each player resamples the song to the stream's rate from where it began playing: Apple's sound can lie between two
// of the second player's frames. Half a frame off, bright music matches at 0.87 frame for frame (20/11/2026), and its
// level comes out that much too low: the match and the level are those of the best point between frames.
Match Between(const std::vector<float>& ref, const std::vector<float>& area, Match found) {
    if (found.offset < kBetweenTaps || found.offset + ref.size() + kBetweenTaps > area.size()) return found;
    const double refPower = Dot(ref.data(), ref.data(), ref.size());
    std::vector<float> read(ref.size());
    Match best = found;
    for (int step = -kBetweenSteps / 2; step <= kBetweenSteps / 2; step++) {
        if (step == 0) continue;
        ReadBetween(area, found.offset, static_cast<double>(step) / kBetweenSteps, read);
        const double power = Dot(read.data(), read.data(), read.size());
        if (power <= 0 || refPower <= 0) continue;
        const double dot = Dot(ref.data(), read.data(), read.size());
        const double match = dot / std::sqrt(refPower * power);
        if (match > best.match) best = {found.offset, match, dot / power};
    }
    return best;
}

// Where `ref` (Apple's sound) lies in `area` (the second player's): a first pass on thinned copies, then every
// offset around its answer at the full rate, then between frames around the best one.
std::optional<Match> Find(const std::vector<float>& ref, const std::vector<float>& area, int sampleRate) {
    if (ref.empty() || area.size() < ref.size()) return std::nullopt;
    if (Dot(ref.data(), ref.data(), ref.size()) / static_cast<double>(ref.size()) < kQuiet) return std::nullopt;
    const size_t by = static_cast<size_t>(std::max(1, sampleRate / kCoarseRate));
    const std::vector<float> thinRef = Thinned(ref, by);
    const std::vector<float> thinArea = Thinned(area, by);
    if (thinRef.empty() || thinArea.size() < thinRef.size()) return std::nullopt;
    const Match coarse = BestOffset(thinRef, thinArea, LikelyOffsets(thinRef, thinArea));
    if (coarse.match < 0) return std::nullopt;
    const size_t last = area.size() - ref.size();
    const size_t centre = coarse.offset * by;
    const size_t from = centre > 2 * by ? centre - 2 * by : 0;
    const Match fine =
        Between(ref, area, BestOffset(ref, area, std::views::iota(from, std::min(last, centre + 2 * by) + 1)));
    if (fine.match < kMinMatch) return std::nullopt;
    return fine;
}

double Lerp(double from, double to, double t) { return from + (to - from) * t; }

// How many frames of nothing a block starts with, or ends with.
size_t EmptyFrames(const float* samples, size_t frames, int channels, bool fromEnd) {
    size_t count = 0;
    while (count < frames) {
        const size_t at = fromEnd ? frames - 1 - count : count;
        const float* frame = samples + at * static_cast<size_t>(channels);
        if (std::any_of(frame, frame + channels, [](float s) { return s != 0; })) break;
        count++;
    }
    return count;
}

// Between a cutoff and none there is no way: the filter is on until it is gone.
double LerpHz(double from, double to, double t) {
    if (t <= 0 || t >= 1) return t <= 0 ? from : to;
    return from > 0 && to > 0 ? Lerp(from, to, t) : std::max(from, to);
}

DeckGains Lerp(const DeckGains& from, const DeckGains& to, double t) {
    return {Lerp(from.main, to.main, t),       Lerp(from.tail, to.tail, t),
            Lerp(from.mainLow, to.mainLow, t), Lerp(from.tailLow, to.tailLow, t),
            Lerp(from.mainFilter, to.mainFilter, t), Lerp(from.tailFilter, to.tailFilter, t),
            Lerp(from.echoSend, to.echoSend, t), Lerp(from.echoReturn, to.echoReturn, t),
            Lerp(from.mainThin, to.mainThin, t), Lerp(from.tailMuffle, to.tailMuffle, t),
            Lerp(from.gate, to.gate, t), Lerp(from.reverbSend, to.reverbSend, t),
            LerpHz(from.mainLowPass, to.mainLowPass, t), LerpHz(from.mainHighPass, to.mainHighPass, t),
            LerpHz(from.tailLowPass, to.tailLowPass, t), LerpHz(from.tailHighPass, to.tailHighPass, t)};
}

bool SameGains(const DeckGains& x, const DeckGains& y) {
    return x.main == y.main && x.tail == y.tail && x.mainLow == y.mainLow && x.tailLow == y.tailLow &&
           x.mainFilter == y.mainFilter && x.tailFilter == y.tailFilter && x.echoSend == y.echoSend &&
           x.echoReturn == y.echoReturn && x.mainThin == y.mainThin && x.tailMuffle == y.tailMuffle &&
           x.gate == y.gate && x.reverbSend == y.reverbSend &&
           x.mainLowPass == y.mainLowPass && x.mainHighPass == y.mainHighPass && x.tailLowPass == y.tailLowPass &&
           x.tailHighPass == y.tailHighPass;
}

double Settled(double value) { return std::abs(value) < kDust ? 0 : value; }

double Cutoff(double amount, double open, double shut, int sampleRate) {
    return std::min(open * std::pow(shut / open, std::clamp(amount, 0.0, 1.0)), 0.45 * sampleRate);
}

// Silence instead of what is no sound: the filters, the echo and the stretch feed on what they gave before, and would
// keep a NaN of Apple's until the end of the mix.
void SilenceNoSound(float* samples, size_t count) {
    for (size_t i = 0; i < count; i++) samples[i] = static_cast<float>(audio::MeasuredSample(samples[i]));
}

}  // namespace

MixDeck::MixDeck() {
    m_mainSweep = {false, kLowPassOpen, kLowPassShut, kSweepQ};
    m_tailSweep = {true, kHighPassOpen, kHighPassShut, kSweepQ};
    for (int stage = 0; stage < 2; stage++) {
        m_mainThin[stage] = {true, kThinOpen, kThinShut, kStageQ[stage]};
        m_tailMuffle[stage] = {false, kMuffleOpen, kMuffleShut, kStageQ[stage]};
        m_mainPass[stage] = m_tailPass[stage] = {stage == 1, kLowPassOpen, kLowPassShut, kPassQ};
    }
}
MixDeck::~MixDeck() = default;

void MixDeck::LowShelf::Clear() {
    z1.fill(0);
    z2.fill(0);
}

// At 0 dB the shelf's output is its input and its state stays zero, so it comes in and goes out without a step.
void MixDeck::LowShelf::Run(float* samples, size_t frames, int channels, double low, int sampleRate) {
    const double gainDb = 20 * std::log10(std::max(low, kLowFloor));
    const audio::BiquadCoefficients c =
        audio::BiquadCoefficients::Design(audio::FilterKind::LowShelf, kLowHz, 1.0, gainDb, sampleRate);
    const auto stride = static_cast<size_t>(channels);
    for (int channel = 0; channel < channels; channel++) {
        double s1 = z1[channel], s2 = z2[channel];
        for (size_t i = 0; i < frames; i++) {
            const double x = samples[i * stride + channel];
            const double y = c.b0 * x + s1;
            s1 = c.b1 * x - c.a1 * y + s2;
            s2 = c.b2 * x - c.a2 * y;
            samples[i * stride + channel] = static_cast<float>(y);
        }
        z1[channel] = s1;
        z2[channel] = s2;
    }
}

void MixDeck::Sweep::Clear() {
    ic1.fill(0);
    ic2.fill(0);
}

// One cutoff per chunk (a few ms), taken halfway through the chunk's move: a sweep lasts seconds, so no step is heard.
void MixDeck::Sweep::Run(float* samples, size_t frames, int channels, double from, double to, int sampleRate) {
    Filter(samples, frames, channels, Cutoff((from + to) * 0.5, open, shut, sampleRate), from > 0 ? 1 : 0,
           to > 0 ? 1 : 0, sampleRate);
}

void MixDeck::Sweep::RunAt(float* samples, size_t frames, int channels, double from, double to, int sampleRate) {
    if (from <= 0 && to <= 0) return Clear();
    const double hz = from > 0 && to > 0 ? (from + to) * 0.5 : std::max(from, to);
    Filter(samples, frames, channels, std::min(hz, 0.45 * sampleRate), from > 0 ? 1 : 0, to > 0 ? 1 : 0, sampleRate);
}

void MixDeck::Sweep::Filter(float* samples, size_t frames, int channels, double hz, double wetFrom, double wetTo,
                            int sampleRate) {
    const bool used = wetFrom + wetTo > 0;
    const double k = 1 / q;
    const double g = std::tan(std::numbers::pi * hz / sampleRate);
    const double a1 = 1 / (1 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    const auto stride = static_cast<size_t>(channels);
    for (int channel = 0; channel < channels; channel++) {
        double s1 = ic1[channel], s2 = ic2[channel];
        for (size_t i = 0; i < frames; i++) {
            const double v0 = samples[i * stride + channel];
            const double v3 = v0 - s2;
            const double v1 = a1 * s1 + a2 * v3;
            const double v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2 * v1 - s1;
            s2 = 2 * v2 - s2;
            if (!used) continue;
            const double wet = Lerp(wetFrom, wetTo, static_cast<double>(i + 1) / static_cast<double>(frames));
            const double filtered = highPass ? v0 - k * v1 - v2 : v2;
            samples[i * stride + channel] = static_cast<float>(v0 + (filtered - v0) * wet);
        }
        ic1[channel] = s1;
        ic2[channel] = s2;
    }
}

bool MixDeck::Echo::Run(const float* in, float* out, size_t frames, int channels, const DeckGains& from,
                        const DeckGains& to, double scale, int sampleRate) {
    if (line.empty()) return false;
    const double lowCoef = 1 - std::exp(-2 * std::numbers::pi * (lowPass > 0 ? lowPass : kEchoLowPassHz) / sampleRate);
    const double baseCoef = lowPass > 0 ? 0 : 1 - std::exp(-2 * std::numbers::pi * kEchoHighPassHz / sampleRate);
    const auto stride = static_cast<size_t>(channels);
    const size_t length = line.size() / stride;
    bool sounding = false;
    for (size_t i = 0; i < frames; i++) {
        const double t = static_cast<double>(i) / static_cast<double>(frames);
        const double send = Lerp(from.echoSend, to.echoSend, t);
        const double back = Lerp(from.echoReturn, to.echoReturn, t) * level * scale;
        for (int c = 0; c < channels; c++) {
            float& slot = line[at * stride + c];
            const double repeat = slot;  // written a delay ago
            const double fed = in[i * stride + c] * send + repeat * feedback;
            low[c] = Settled(low[c] + lowCoef * (fed - low[c]));
            base[c] = Settled(base[c] + baseCoef * (low[c] - base[c]));
            slot = static_cast<float>(Settled(low[c] - base[c]));
            const double heard = repeat * back;
            out[i * stride + c] += static_cast<float>(heard);
            sounding = sounding || std::abs(heard) > kSilent;
        }
        at = at + 1 == length ? 0 : at + 1;
    }
    return sounding;
}

void MixDeck::Open(int sampleRate, double holdSeconds, int channels) {
    if (sampleRate <= 0 || !(holdSeconds > 0) || channels < 1 || channels > kMaxChannels) return;
    // Made before the lock: the audio threads never wait for memory.
    const auto width = static_cast<size_t>(channels);
    const size_t hold = static_cast<size_t>(holdSeconds * sampleRate);
    std::vector<float> tail(hold * width);
    std::vector<float> history(static_cast<size_t>(kHistorySeconds * sampleRate));
    std::vector<float> dry(kChunk * width), wet(kChunk * width);
    std::vector<float> in(static_cast<size_t>(kChunk * kMaxSpeed + 2) * width);
    std::vector<float> check((kChunk + 2) * width);  // a frame more on each side (Measure)
    std::vector<Point> curve;
    curve.reserve(kCurvePoints * 2);
    curve.push_back({0, DeckGains{}});
    std::unique_ptr<TempoStretch> old;
    std::vector<float> oldEcho, oldLoop;
    std::vector<Roll> oldRolls;
    Gate oldGate;
    Reverb oldReverb;
    Remixed oldMainRemix, oldTailRemix;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_echo.line.swap(oldEcho);
        m_echo = Echo{};
        std::swap(m_reverb, oldReverb);
        std::swap(m_mainRemix, oldMainRemix);
        std::swap(m_tailRemix, oldTailRemix);
        m_loop.swap(oldLoop);
        m_loopFrames = m_loopSeam = m_loopKept = 0;
        m_loopAt = -1;
        m_loopHeld = false;
        m_rolls.swap(oldRolls);
        std::swap(m_gate, oldGate);
        m_voiceOut = VoiceOut{};
        m_tailVoice.store(1, std::memory_order_relaxed);
        m_tailTime.store(-1, std::memory_order_relaxed);
        m_heardFrame = 0;
        m_heardTime = 0;
        m_heardStep = sampleRate > 0 ? 1.0 / static_cast<double>(sampleRate) : 0;
        m_rate = sampleRate;
        m_channels = channels;
        m_hold = hold;
        m_tail.swap(tail);
        m_history.swap(history);
        m_dry.swap(dry);
        m_wet.swap(wet);
        m_in.swap(in);
        m_check.swap(check);
        m_curve.swap(curve);
        m_tailFrames = m_tailSent = m_mainFrames = 0;
        m_mainFeed = m_tailFeed = Feed{};
        m_otherRate = 0;
        m_otherCarry = 0;
        m_leftStream = 0;
        m_aligned = m_exact = m_apartKnown = false;
        m_apart = m_delay = 0;
        m_oldEnd.reset();
        m_emptyEnd = m_emptyHead = 0;
        m_headCounted = false;
        m_mainShelf.Clear();
        m_tailShelf.Clear();
        m_mainSweep.Clear();
        m_tailSweep.Clear();
        for (Sweep& stage : m_mainThin) stage.Clear();
        for (Sweep& stage : m_tailMuffle) stage.Clear();
        for (Sweep& pass : m_mainPass) pass.Clear();
        for (Sweep& pass : m_tailPass) pass.Clear();
        m_residualDb = NAN;
        m_followed = 0;
        RestartMeasure();
        old = std::move(m_stretch);
        m_state = Stretch::Off;
        m_rateTo = 1;
        m_glideTo = 0;
        m_open = true;
    }
}

void MixDeck::Close() {
    std::vector<float> tail, history, echo, loop;
    std::vector<Roll> rolls;
    Gate gate;
    Reverb reverb;
    Remixed mainRemix, tailRemix;
    std::unique_ptr<TempoStretch> stretch;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_open = m_aligned = false;
        m_curve.assign(1, Point{});
        m_tail.swap(tail);
        m_history.swap(history);
        m_echo.line.swap(echo);
        std::swap(m_reverb, reverb);
        std::swap(m_mainRemix, mainRemix);
        std::swap(m_tailRemix, tailRemix);
        m_loop.swap(loop);
        m_rolls.swap(rolls);
        std::swap(m_gate, gate);
        m_voiceOut = VoiceOut{};
        m_tailVoice.store(1, std::memory_order_relaxed);
        m_tailTime.store(-1, std::memory_order_relaxed);
        m_loopFrames = 0;
        m_loopAt = -1;
        m_loopHeld = false;
        stretch = std::move(m_stretch);
        m_state = Stretch::Off;
    }
}

bool MixDeck::Feed::Note(const DeckBlock& block, std::uint64_t count, int sampleRate) {
    const bool fresh = stream != block.stream;
    if (fresh) {
        stream = block.stream;
        origin = count;
        blocks = 0;
    }
    const size_t at = static_cast<size_t>(blocks % kBlocks);
    taken[at] = static_cast<std::int64_t>(count - origin) - static_cast<std::int64_t>(block.queued);
    ahead[at] = static_cast<double>(taken[at]) - sampleRate * block.now;
    blocks++;
    return fresh;
}

bool MixDeck::Feed::Settled() const { return blocks >= kBlocks + kPreRollBlocks; }

// What Windows takes at once: every count of frames taken is a multiple of it.
std::int64_t MixDeck::Feed::Period() const {
    std::int64_t period = 0;
    for (std::int64_t value : taken) period = std::gcd(period, value - taken[0]);
    return period;
}

// The frames taken against the clock, right after Windows took some: the same instant for every stream.
double MixDeck::Feed::Ahead() const { return *std::max_element(ahead.begin(), ahead.end()); }

// How many frames further the second player's stream is than Apple's, counted as the deck counts them, at any one
// instant of the speakers. Windows has taken a whole number of periods from each stream, but the deck met Apple's
// stream on its way: each count is whole periods plus what it began at, which every block shows (`left`).
std::optional<std::int64_t> MixDeck::Apart() const {
    if (!m_mainFeed.Settled() || !m_tailFeed.Settled()) return std::nullopt;
    const std::int64_t period = std::gcd(m_mainFeed.Period(), m_tailFeed.Period());
    if (period <= 0) return std::nullopt;
    auto left = [period](const Feed& feed) { return ((feed.taken[0] % period) + period) % period; };
    const std::int64_t odd = left(m_tailFeed) - left(m_mainFeed);
    const double apart = m_tailFeed.Ahead() - m_mainFeed.Ahead() - static_cast<double>(odd);
    return std::llround(apart / static_cast<double>(period)) * period + odd +
           static_cast<std::int64_t>(m_tailFeed.origin) - static_cast<std::int64_t>(m_mainFeed.origin);
}

bool MixDeck::Audible() const {
    return m_curve.back().gains.tail > 0 || GainsAt(static_cast<std::int64_t>(m_tailSent)).tail > 0;
}

DeckGains MixDeck::GainsAt(std::int64_t at) const {
    if (at >= m_curve.back().at) return m_curve.back().gains;
    for (size_t i = m_curve.size() - 1; i > 0; i--) {
        const Point& from = m_curve[i - 1];
        const Point& to = m_curve[i];
        if (at >= from.at) {
            return Lerp(from.gains, to.gains, static_cast<double>(at - from.at) / static_cast<double>(to.at - from.at));
        }
    }
    return m_curve.front().gains;
}

// Shortens a chunk so that it ends at the next point of the gains: between two points they move in a straight line.
size_t MixDeck::UntilPoint(std::int64_t at, size_t frames) const {
    for (const Point& point : m_curve) {
        if (point.at > at) return static_cast<size_t>(std::min<std::int64_t>(static_cast<std::int64_t>(frames), point.at - at));
    }
    return frames;
}

std::optional<DeckStep> MixDeck::Align(double leadHint, double aTime, double volume) {
    int openRate = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        openRate = m_rate;
    }
    // Sized before the lock is taken for good: the audio threads wait for it, never for memory.
    std::vector<float> ref, area;
    ref.reserve(static_cast<size_t>(kWindowSeconds * openRate));
    area.reserve(ref.capacity() + 2 * static_cast<size_t>(kSearchSeconds * openRate));
    std::uint64_t refEnd = 0;
    std::int64_t areaStart = 0;
    std::int64_t apart = 0;
    std::uint64_t mainStream = 0;
    std::uint64_t tailStream = 0;
    size_t window = 0;
    int rate = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_open) return std::nullopt;
        if (m_aligned && Audible()) return DeckStep{(static_cast<double>(m_tailFrames) - m_cursor) / m_rate, 1};
        const std::optional<std::int64_t> streams = Apart();
        if (!streams) return std::nullopt;
        apart = *streams;
        mainStream = m_mainFeed.stream;
        tailStream = m_tailFeed.stream;
        rate = m_rate;
        window = static_cast<size_t>(kWindowSeconds * rate);
        const auto search = static_cast<std::int64_t>(kSearchSeconds * rate);
        if (m_mainFrames < window || m_tailFrames < window) return std::nullopt;
        const auto newest = static_cast<std::int64_t>(m_tailFrames);
        const std::int64_t guess = newest - std::llround(leadHint * rate) - static_cast<std::int64_t>(window);
        const std::int64_t oldest = std::max<std::int64_t>(0, newest - static_cast<std::int64_t>(m_hold));
        const std::int64_t low = std::max(oldest, guess - search);
        const std::int64_t high = std::min(newest - static_cast<std::int64_t>(window), guess + search);
        if (high < low) return std::nullopt;
        ref.resize(window);
        for (size_t i = 0; i < window; i++) {
            ref[i] = m_history[(m_mainFrames - window + i) % m_history.size()];
        }
        area.resize(static_cast<size_t>(high - low) + window);
        for (size_t i = 0; i < area.size(); i++) {
            const size_t at = static_cast<size_t>((static_cast<std::uint64_t>(low) + i) % m_hold);
            area[i] = Mono(m_tail.data() + at * static_cast<size_t>(m_channels));
        }
        refEnd = m_mainFrames;
        areaStart = low;
    }
    const std::optional<Match> found = Find(ref, area, rate);
    if (!found) return std::nullopt;
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || m_rate != rate || (m_aligned && Audible())) return std::nullopt;
    if (m_mainFeed.stream != mainStream || m_tailFeed.stream != tailStream) return std::nullopt;
    // Apple's frame n is the same samples as frame n + delay of the second player's sound. What the second
    // player's stream is handed now leaves the speakers with Apple's frame m_tailSent - apart: the deck's copy of
    // that very frame is what must go out now.
    const std::int64_t delay = areaStart + static_cast<std::int64_t>(found->offset) -
                               (static_cast<std::int64_t>(refEnd) - static_cast<std::int64_t>(window));
    const std::int64_t heard = static_cast<std::int64_t>(m_tailSent) - apart;
    const std::int64_t lead = static_cast<std::int64_t>(m_tailFrames) - (heard + delay);
    const DeckStep step{static_cast<double>(lead) / rate, found->match, found->scale};
    if (lead <= 0 || static_cast<size_t>(lead) >= m_hold) return step;
    // The very place the deck already plays: what it measured of it stands. Reset at each look, a copy measured too far
    // off was looked for again four times a second and never measured when the mix was due (issue #15).
    if (m_aligned && m_exact && delay == m_delay && apart == m_apart) return step;
    m_delay = delay;
    m_apart = apart;
    m_exact = m_apartKnown = true;
    m_cursor = static_cast<double>(heard + delay);
    m_pos = aTime + static_cast<double>(heard - static_cast<std::int64_t>(refEnd)) / rate;
    m_scale = found->scale;
    m_alignVolume = m_volume = volume;
    m_aligned = true;
    // The loop's place in the second player's sound, which it may already have begun to give.
    m_loopAt = m_loopFrames > 0 ? std::llround(m_cursor + (m_loopFrom - m_pos) * rate) : -1;
    m_loopKept = 0;
    m_loopHeld = false;
    m_state = Stretch::Off;
    m_residualDb = NAN;
    m_unmeasured = "not measured yet since it was found";
    m_followed = 0;
    RestartMeasure();
    return step;
}

void MixDeck::SetStretch(double from, double first, double rate) {
    int sampleRate = 0;
    int channels = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        sampleRate = m_rate;
        channels = m_channels;
    }
    const bool wanted = rate != 1 && first > from && sampleRate > 0;
    std::unique_ptr<TempoStretch> stretch = wanted ? std::make_unique<TempoStretch>(sampleRate, channels) : nullptr;
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || m_rate != sampleRate || m_channels != channels || m_state != Stretch::Off) return;
    m_stretch.swap(stretch);  // the old one, if any, goes after the lock
    m_from = from;
    m_rateTo = wanted ? rate : 1;
    m_glideTo = 0;
    m_rampFrames = wanted ? static_cast<std::uint64_t>(std::llround(2 * (first - from) / (1 + rate) * sampleRate)) : 0;
}

void MixDeck::SetGlide(double from, double to, double rate) {
    SetStretch(from, to, rate);
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_stretch && m_state == Stretch::Off && m_from == from) m_glideTo = to;
}

double MixDeck::NextLead(double speed) const {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_stretch || m_rate <= 0) return 0;
    return (m_stretch->InputLatency() + m_stretch->OutputLatency() * speed) / m_rate;
}

bool MixDeck::Nudge(double seconds) {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || m_state != Stretch::On || !std::isfinite(seconds)) return false;
    const double left = m_nudgeLeft + seconds * m_rate;  // with the one still under way
    if (std::abs(left) > kMostNudge * m_rate) return false;
    m_nudgeLeft = left;
    m_nudgeStep = m_nudgeLeft / (kNudgeSeconds * m_rate);
    return true;
}

void MixDeck::SetEcho(double delay, double feedback, double level, double lowPass) {
    int sampleRate = 0;
    int channels = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        sampleRate = m_rate;
        channels = m_channels;
    }
    const size_t frames = sampleRate > 0 && delay > 0 ? static_cast<size_t>(std::llround(delay * sampleRate)) : 0;
    std::vector<float> line(frames * static_cast<size_t>(channels));
    std::lock_guard<std::mutex> guard(m_lock);  // released before `line`, now the old one, is freed
    if (!m_open || m_rate != sampleRate || m_channels != channels) return;
    m_echo.line.swap(line);
    m_echo.at = 0;
    m_echo.feedback = std::clamp(feedback, 0.0, 0.95);
    m_echo.level = std::clamp(level, 0.0, kMaxEchoLevel);
    m_echo.lowPass = lowPass;
    m_echo.low.fill(0);
    m_echo.base.fill(0);
}

void MixDeck::SetReverb() {
    int sampleRate = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_open || m_channels != 2) return;
        sampleRate = m_rate;
    }
    Reverb reverb(sampleRate);
    std::lock_guard<std::mutex> guard(m_lock);  // released before `reverb`, now the old one, is freed
    if (m_open && m_rate == sampleRate && m_channels == 2) std::swap(m_reverb, reverb);
}

void MixDeck::SetRemix(const Remix& remix, double nextTempo, double first, double last) {
    int sampleRate = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_open || m_channels != 2) return;
        sampleRate = m_rate;
    }
    Remixed main{RemixFx(sampleRate, nextTempo), remix.next, first, last, remix.tempo / 60};
    Remixed tail{RemixFx(sampleRate, remix.tempo), remix.current, first, last, remix.tempo / 60};
    std::lock_guard<std::mutex> guard(m_lock);  // released before `main` and `tail`, now the old ones, are freed
    if (!m_open || m_rate != sampleRate || m_channels != 2) return;
    std::swap(m_mainRemix, main);
    std::swap(m_tailRemix, tail);
}

void MixDeck::EndRemix() {
    std::lock_guard<std::mutex> guard(m_lock);
    m_mainRemix.leaving = m_tailRemix.leaving = true;
}

// The effects count their beats from the very frame at which A is at the first key, and go by A's time: B starts some
// 60 ms late, that much further into it (MixSession::LearnSwitchDelay), so its beats are not counted from its start.
void MixDeck::Remixed::Run(float* samples, size_t frames, double from, double to, int sampleRate) {
    if (fx.Empty() || frames == 0) return;
    size_t skipped = 0;
    if (!started) {
        if (!(to > first)) return;
        if (from < first) skipped = std::min(frames, static_cast<size_t>(std::llround((first - from) / (to - from) * static_cast<double>(frames))));
        started = true;
    }
    const bool over = leaving || to >= last;
    if (over && after > static_cast<size_t>(kRemixOutSeconds * sampleRate)) return;
    if (over) after += frames;
    RemixSettings now = SettingsAt(song, std::clamp(from, first, last));
    if (over) {
        for (RemixSettings::Filter& filter : now.filters) filter.on = false;
        now.repeater.on = now.gate.on = now.flanger.on = now.delay.on = now.reverb.on = false;
    }
    fx.Place((std::max(from, first) - first) * beatsPerSecond);
    fx.Run(samples + skipped * 2, frames - skipped, now);
}

void MixDeck::SetLoop(double from, double length, const std::vector<LoopRoll>& rolls) {
    int sampleRate = 0;
    int channels = 0;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        sampleRate = m_rate;
        channels = m_channels;
    }
    const size_t frames = sampleRate > 0 && length > 0 ? static_cast<size_t>(std::llround(length * sampleRate)) : 0;
    const size_t seam = std::min(frames / 2, static_cast<size_t>(kLoopSeamSeconds * sampleRate));
    std::vector<float> loop((frames + seam) * static_cast<size_t>(channels));
    // Each roll on a whole turn of the one before, to the frame: rounding the times apart would leave a frame out.
    std::vector<Roll> kept;
    std::uint64_t at = 0;
    size_t turn = frames;
    for (const LoopRoll& roll : rolls) {
        const auto rollFrames = static_cast<size_t>(std::llround(roll.length * sampleRate));
        if (frames == 0 || rollFrames == 0 || rollFrames >= turn) break;
        const double offset = (roll.at - from) * sampleRate;
        const double turnsAfter = (offset - static_cast<double>(at)) / static_cast<double>(turn);
        const auto turns = static_cast<std::uint64_t>(std::max<long long>(1, std::llround(turnsAfter)));
        at += turns * turn;
        kept.push_back({at, rollFrames});
        turn = rollFrames;
    }
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || m_rate != sampleRate || m_channels != channels) return;
    m_loop.swap(loop);
    m_rolls.swap(kept);
    m_loopFrom = from;
    m_loopFrames = frames;
    m_loopSeam = seam;
    m_loopAt = m_aligned && frames > 0 ? std::llround(m_cursor + (from - m_pos) * m_rate) : -1;
    m_loopKept = 0;
    m_loopHeld = false;
}

void MixDeck::SetGate(const Gate& gate) {
    Gate copy = gate;  // made before the lock; the old one goes after it
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open) return;
    std::swap(m_gate, copy);
}

void MixDeck::SetVoiceOut(const VoiceOut& voiceOut) {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_open) m_voiceOut = voiceOut;
}

bool MixDeck::LoopHeld() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_open && m_loopHeld;
}

void MixDeck::SetGains(const DeckGains& gains, double volume) {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_volume = volume;
        if (!m_open || SameGains(m_curve.back().gains, gains)) return;
    }
    SetGainsAhead({{kGainSeconds, gains}}, volume);
}

void MixDeck::SetGainsAhead(const std::vector<std::pair<double, DeckGains>>& points, double volume) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_volume = volume;
    if (!m_open || points.empty()) return;
    // From where neither stream has written yet, so that both play the very same line.
    const std::int64_t written = std::max(static_cast<std::int64_t>(m_tailSent),
                                          static_cast<std::int64_t>(m_mainFrames) + m_apart);
    // And from where the line has got to there: a ramp not ended yet gives way to the new one. Queued behind it,
    // gains moved at every tick (ticks come faster than a ramp lasts) fell further behind each time: a song filtered
    // over a bar was cut more than a second after its bar (18/11/2026).
    const DeckGains reached = GainsAt(written);
    while (m_curve.size() > 1 && m_curve.back().at > written) m_curve.pop_back();
    if (m_curve.back().at > written) {
        m_curve.back() = {written, reached};
    } else if (m_curve.back().at < written) {
        m_curve.push_back({written, reached});
    }
    for (const auto& [seconds, gains] : points) {
        const std::int64_t at = written + std::max<std::int64_t>(1, std::llround(seconds * m_rate));
        if (at > m_curve.back().at) m_curve.push_back({at, gains});
    }
    if (m_curve.size() > kCurvePoints) {
        m_curve.erase(m_curve.begin(), m_curve.begin() + static_cast<std::ptrdiff_t>(m_curve.size() - kCurvePoints));
    }
}

// Where the old stream's last frame was heard is known to the sample, and so is where the new stream's first one
// is, once Windows has taken enough blocks of it: no clock of either player comes into it.
std::optional<double> MixDeck::SwitchGap() const {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || !m_oldEnd || !m_headCounted) return std::nullopt;
    // More than the player's own padding: the song itself starts silent, and its first sound tells nothing.
    if (m_emptyHead > static_cast<std::uint64_t>(kMaxPadSeconds * m_rate)) return std::nullopt;
    const std::optional<std::int64_t> apart = Apart();
    if (!apart) return std::nullopt;
    const std::int64_t first = static_cast<std::int64_t>(m_mainFeed.origin + m_emptyHead) + *apart;
    return static_cast<double>(first - *m_oldEnd) / m_rate;
}

std::optional<double> MixDeck::ApartDrift() const {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || !m_apartKnown || m_rate <= 0) return std::nullopt;
    const std::optional<std::int64_t> apart = Apart();
    if (!apart) return std::nullopt;
    return static_cast<double>(*apart - m_apart) / m_rate;
}

std::optional<double> MixDeck::Time() const {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || !m_aligned) return std::nullopt;
    return m_pos;
}

double MixDeck::TailSeconds() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_open && m_rate > 0 ? static_cast<double>(m_tailFrames) / m_rate : 0;
}

double MixDeck::ResidualDb() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_residualDb;
}

std::string MixDeck::Unmeasured() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_unmeasured;
}

std::int64_t MixDeck::FramesFollowed() const {
    std::lock_guard<std::mutex> guard(m_lock);
    return m_followed;
}

void MixDeck::RestartMeasure() {
    m_residualErrors.fill(0);
    m_residualCrosses.fill(0);
    m_residualPower = 0;
    m_residualFrames = 0;
}

// False when the ring does not hold all of [from, from + frames): not received yet, or already written over.
bool MixDeck::ReadTail(std::uint64_t from, size_t frames, float* out) const {
    if (from + frames > m_tailFrames || from + m_hold < m_tailFrames) return false;
    const auto width = static_cast<size_t>(m_channels);
    for (size_t done = 0; done < frames;) {
        const size_t at = static_cast<size_t>((from + done) % m_hold);
        const size_t count = std::min(frames - done, m_hold - at);
        std::copy_n(m_tail.begin() + static_cast<std::ptrdiff_t>(at * width), count * width, out + done * width);
        done += count;
    }
    return true;
}

float MixDeck::Mono(const float* frame) const {
    float sum = 0;
    for (int c = 0; c < m_channels; c++) sum += frame[c];
    return m_channels == 2 ? sum * 0.5f : sum / static_cast<float>(m_channels);
}

// The deck's A from the second player's frame `from` on: what it gave, and past the loop's start the loop it kept.
bool MixDeck::ReadSong(std::uint64_t from, size_t frames, float* out) const {
    if (!m_loopHeld) return ReadTail(from, frames, out);
    const auto start = static_cast<std::uint64_t>(m_loopAt);
    const auto width = static_cast<size_t>(m_channels);
    size_t done = 0;
    if (from < start) {
        done = static_cast<size_t>(std::min<std::uint64_t>(frames, start - from));
        if (!ReadTail(from, done, out)) return false;
    }
    for (; done < frames; done++) {
        if (!m_rolls.empty()) {
            LoopFrame(from + done - start, out + done * width);
            continue;
        }
        const size_t k = m_loopSeam + static_cast<size_t>((from + done - start) % m_loopFrames);
        std::copy_n(m_loop.data() + k * width, width, out + done * width);
    }
    return true;
}

// The loop's frame `offset` frames after its start, in the turns of the loop or of the roll under way. A roll's end
// goes over, across its last frames, into what led into the loop's start, as the loop's own end does (KeepLoop).
void MixDeck::LoopFrame(std::uint64_t offset, float* out) const {
    std::uint64_t base = 0;
    size_t length = m_loopFrames;
    for (const Roll& roll : m_rolls) {
        if (offset < roll.from) break;
        base = roll.from;
        length = roll.frames;
    }
    const auto p = static_cast<size_t>((offset - base) % length);
    const auto width = static_cast<size_t>(m_channels);
    const float* at = m_loop.data() + (m_loopSeam + p) * width;
    std::copy_n(at, width, out);
    const size_t seam = std::min(m_loopSeam, length / 2);
    if (length == m_loopFrames || seam == 0 || p + seam < length) return;
    const float w = static_cast<float>(p + seam - length + 1) / static_cast<float>(seam);  // 1 on the last
    const float* before = m_loop.data() + (m_loopSeam + p - length) * width;
    for (size_t c = 0; c < width; c++) out[c] += (before[c] - out[c]) * w;
}

// A's time heard at the second player's stream frame `tailFrame`, from where the deck's copy last went out.
double MixDeck::HeardAt(std::int64_t tailFrame) const {
    return m_heardTime + static_cast<double>(tailFrame - m_heardFrame) * m_heardStep;
}

// Copies what came in of the loop, from a seam before its start. Once all of it is there, its last frames go over
// into those that led into its start, so that it follows itself as A led into it: no click at each turn.
void MixDeck::KeepLoop() {
    const std::int64_t start = m_loopAt - static_cast<std::int64_t>(m_loopSeam);
    const size_t total = m_loopFrames + m_loopSeam;
    const auto width = static_cast<size_t>(m_channels);
    while (m_loopKept < total) {
        const std::int64_t from = start + static_cast<std::int64_t>(m_loopKept);
        const std::int64_t given = static_cast<std::int64_t>(m_tailFrames) - from;
        if (given <= 0) return;  // not given yet
        const size_t count = static_cast<size_t>(std::min<std::int64_t>(static_cast<std::int64_t>(total - m_loopKept), given));
        // Before the second player's first frame, or already written over: no loop, A plays on as it is.
        if (from < 0 || !ReadTail(static_cast<std::uint64_t>(from), count, m_loop.data() + m_loopKept * width)) {
            m_loopAt = -1;
            return;
        }
        m_loopKept += count;
    }
    for (size_t j = 0; j < m_loopSeam; j++) {
        const float w = static_cast<float>(j + 1) / static_cast<float>(m_loopSeam);  // 1 on the last: A before the start
        float* end = m_loop.data() + (m_loopFrames + j) * width;
        const float* before = m_loop.data() + j * width;
        for (size_t c = 0; c < width; c++) end[c] += (before[c] - end[c]) * w;
    }
    m_loopHeld = true;
}

// Shortens a chunk so that it ends where the stretch warms up, starts to move, or reaches its speed.
size_t MixDeck::UntilEvent(size_t frames) {
    if (!m_stretch) return frames;
    auto until = [&](double aTime) { return static_cast<std::int64_t>(std::ceil((aTime - m_pos) * m_rate)); };
    if (m_state == Stretch::Off) {
        const std::int64_t left = until(m_from - kWarmSeconds);
        if (left > 0) return std::min(frames, static_cast<size_t>(left));
        m_stretch->Reset();
        m_feed = static_cast<std::uint64_t>(m_cursor) + static_cast<std::uint64_t>(m_stretch->Latency());
        m_feedDebt = 0;
        m_nudgeLeft = m_nudgeStep = 0;
        m_state = Stretch::Warming;
    }
    if (m_state == Stretch::Warming) {
        const std::int64_t left = until(m_from);
        if (left > 0) return std::min(frames, static_cast<size_t>(left));
        m_rampDone = 0;
        m_state = Stretch::On;
    }
    if (m_glideTo > 0) {
        const std::int64_t left = until(m_glideTo);
        return left > 0 ? std::min(frames, static_cast<size_t>(left)) : frames;
    }
    if (m_rampDone < m_rampFrames) return std::min(frames, static_cast<size_t>(m_rampFrames - m_rampDone));
    return frames;
}

// The next `frames` of the deck's copy of A, into m_dry. False, with silence, when the second player's sound is
// not there: the reading waits where it is.
// A nudge under way: the frames the stretch is given less of (more of, when negative) for this block, over its second
// as many frames go out (Nudge).
double MixDeck::TakeNudge(size_t frames) {
    if (m_state != Stretch::On || m_nudgeLeft == 0) return 0;
    const double step = m_nudgeLeft > 0 ? std::min(m_nudgeStep * frames, m_nudgeLeft)
                                        : std::max(m_nudgeStep * frames, m_nudgeLeft);
    m_nudgeLeft -= step;
    return step;
}

bool MixDeck::NextTail(size_t frames) {
    const auto width = static_cast<size_t>(m_channels);
    auto starved = [&] {
        std::fill_n(m_dry.begin(), frames * width, 0.0f);
        return false;
    };
    if (m_state == Stretch::Off) {
        if (!ReadSong(static_cast<std::uint64_t>(m_cursor), frames, m_dry.data())) return starved();
        m_tailRemix.Run(m_dry.data(), frames, m_pos, m_pos + static_cast<double>(frames) / m_rate, m_rate);
        m_cursor += static_cast<double>(frames);
        m_pos += static_cast<double>(frames) / m_rate;
        return true;
    }
    double speed = 1;
    if (m_state == Stretch::On && m_glideTo > 0) {
        const double bend = (m_rateTo - 1) / (m_glideTo - m_from);
        const double now = 1 + bend * std::clamp(m_pos - m_from, 0.0, m_glideTo - m_from);
        // The speed halfway through the chunk, so that the song's time comes out as the plan counts it.
        const double half = now * static_cast<double>(frames) * 0.5 / m_rate;
        speed = 1 + bend * std::clamp(m_pos + half - m_from, 0.0, m_glideTo - m_from);
    } else if (m_state == Stretch::On) {
        const double done = m_rampFrames > 0
                                ? std::min(1.0, (static_cast<double>(m_rampDone) + frames * 0.5) / m_rampFrames)
                                : 1.0;
        speed = 1 + (m_rateTo - 1) * done;
    }
    const double owed = frames * speed + m_feedDebt - TakeNudge(frames);
    const size_t take = static_cast<size_t>(owed);
    if (take * width > m_in.size() || !ReadSong(m_feed, take, m_in.data())) return starved();
    // Read before the stretch is fed: starved, it must not be given the same sound twice.
    const bool warming = m_state == Stretch::Warming;
    if (warming && !ReadSong(static_cast<std::uint64_t>(m_cursor), frames, m_dry.data())) return starved();
    // Its effects before the stretch, in the song's own time: their beats then move with the song's as its speed does.
    const double inTime = m_pos + (static_cast<double>(m_feed) - m_cursor) / m_rate;
    m_tailRemix.Run(m_in.data(), take, inTime, inTime + static_cast<double>(take) / m_rate, m_rate);
    m_stretch->Process(m_in.data(), take, m_wet.data(), frames);
    if (warming) {
        // Both copies say the same thing at the same time: the stretched one replaces the plain one just before A
        // starts to move.
        const double blendFrom = m_from - kBlendSeconds;
        for (size_t i = 0; i < frames; i++) {
            const double at = m_pos + static_cast<double>(i) / m_rate;
            const float wet = static_cast<float>(std::clamp((at - blendFrom) / kBlendSeconds, 0.0, 1.0));
            for (size_t c = i * width; c < (i + 1) * width; c++) m_dry[c] += (m_wet[c] - m_dry[c]) * wet;
        }
    } else {
        std::copy_n(m_wet.begin(), frames * width, m_dry.begin());
        m_rampDone += frames;
    }
    m_feedDebt = owed - static_cast<double>(take);
    m_feed += take;
    m_cursor += static_cast<double>(take);
    m_pos += static_cast<double>(take) / m_rate;
    return true;
}

// One player can follow a clock of its own: on a laptop's sound chip the copy slid from Apple's sound by a frame every
// few seconds, and a copy measured -24 dB when found was -15 dB seven seconds later (issue #15). Tens of microseconds
// are never heard, and the deck is not while it measures: when the copy a frame one way is clearly nearer Apple's sound
// and the copy a frame the other way far off, the deck moves there. A copy off in another way (another decoder's, a
// wrong place) is about as far a frame either side: the deck stays.
void MixDeck::Follow() {
    const std::array<double, 3>& error = m_residualErrors;
    int step = 0;
    if (error[0] < error[1] * kSlideMargin && error[2] > error[1] * kSlideFar) step = -1;
    if (error[2] < error[1] * kSlideMargin && error[0] > error[1] * kSlideFar) step = 1;
    m_delay += step;
    m_cursor += step;
    m_followed += step;
}

// The error left once the copy is read between two frames, where it comes nearest Apple's sound. The two players lie a
// fraction of a frame apart, which is not heard, yet half a frame measured -12.6 dB once Apple's Sound Enhancer had
// lifted the treble (issue #5). A lost block, a wrong place or another level stays as far between two frames.
double MixDeck::NearestError() const {
    double least = m_residualErrors[1];
    for (size_t side = 0; side < 2; side++) {
        const double here = m_residualErrors[1], there = m_residualErrors[side * 2], cross = m_residualCrosses[side];
        const double spread = here - 2 * cross + there;
        if (spread <= 0) continue;
        const double part = std::clamp((here - cross) / spread, 0.0, 1.0);
        const double left = (1 - part) * (1 - part) * here + 2 * part * (1 - part) * cross + part * part * there;
        least = std::min(least, std::max(left, 0.0));
    }
    return least;
}

// While Apple's player still plays A alone: how far the deck's copy is from it, for the journal and the session.
// Under a few kilohertz only: the two players resample the song from places a fraction of a frame apart, and higher
// up half a frame is far (bright music at 96 kHz, 20/11/2026: -8 dB over the whole band, -22 dB under kMeasureHz; the
// band follows the stream's rate, kMeasureRate), while a lost
// block or a wrong place is over 0 dB in any band and a wrong level the same in all.
void MixDeck::Measure(const float* samples, std::uint64_t mainFrame, size_t frames, double scale) {
    // The copy a frame earlier and a frame later as well (Follow).
    const std::int64_t from = static_cast<std::int64_t>(mainFrame) + m_delay - 1;
    if (from < 0 || !ReadTail(static_cast<std::uint64_t>(from), frames + 2, m_check.data())) {
        // No copy to compare: the second player stopped giving sound (it moved to a stream of its own at another rate,
        // 20/11/2026). What was measured before says nothing of what the deck would play now.
        m_unmeasured = from >= 0 && static_cast<std::uint64_t>(from) + frames + 2 > m_tailFrames
                           ? "the second player's sound ran out"
                           : "the second player ran too far ahead";
        m_residualDb = NAN;
        RestartMeasure();
        return;
    }
    // Two one-pole low-passes, from rest at each chunk: Apple's sound and the difference go through the same ones.
    const double coef = 1 - std::exp(-2 * std::numbers::pi * kMeasureHz / kMeasureRate);
    double main1 = 0, main2 = 0;
    std::array<double, 3> error1{}, error2{};
    const auto width = static_cast<size_t>(m_channels);
    for (size_t i = 0; i < frames; i++) {
        const double main = Mono(samples + i * width);
        main1 += coef * (main - main1);
        main2 += coef * (main1 - main2);
        m_residualPower += main2 * main2;
        for (size_t lag = 0; lag < error1.size(); lag++) {
            const double tail = Mono(m_check.data() + (i + lag) * width) * scale;
            error1[lag] += coef * (main - tail - error1[lag]);
            error2[lag] += coef * (error1[lag] - error2[lag]);
            m_residualErrors[lag] += error2[lag] * error2[lag];
        }
        m_residualCrosses[0] += error2[0] * error2[1];
        m_residualCrosses[1] += error2[1] * error2[2];
    }
    m_residualFrames += frames;
    if (m_residualFrames < static_cast<size_t>(kMeasureSeconds * m_rate)) return;
    if (m_residualPower / static_cast<double>(m_residualFrames) > kQuiet) {
        m_residualDb = 10 * std::log10(std::max(NearestError() / m_residualPower, 1e-12));
        Follow();
        m_unmeasured = "";
    } else if (std::isnan(m_residualDb)) {
        m_unmeasured = "Apple's sound too quiet to compare";
    }
    RestartMeasure();
}

// Whether a block is Apple's stream as the deck follows it. A block of another kind than the deck's is taken only on
// the stream Apple's player moves on to, and a stream it left is never taken back.
bool MixDeck::TakeMainBlock(const DeckBlock& block, int sampleRate, int channels) {
    if (block.stream != 0 && block.stream == m_leftStream) return false;
    const bool own = sampleRate == m_rate && channels == m_channels;
    const bool known = m_mainFeed.stream != 0;
    const bool fresh = known && block.stream != m_mainFeed.stream;
    if (!own && !fresh && (!known || m_otherRate != sampleRate)) return false;
    if (fresh) {
        LeaveMainStream();
        m_otherRate = own ? 0 : sampleRate;
        m_otherCarry = 0;
    }
    if (m_otherRate == 0) {
        m_mainFeed.Note(block, m_mainFrames, m_rate);
    } else if (fresh) {
        // Its blocks are not counted at the deck's rate: its place stays the one its first block gives.
        m_mainFeed = Feed{};
        m_mainFeed.stream = block.stream;
        m_mainFeed.origin = m_mainFrames;
    }
    return true;
}

// Apple's player moved on to another stream (the next song): both players write at the same pace, so what each is
// handed now is heard about together. Near enough for the curves; nothing is compared any more.
void MixDeck::LeaveMainStream() {
    m_leftStream = m_mainFeed.stream;
    m_mainRemix.fx.Restart();
    m_oldEnd.reset();
    if (m_exact) m_oldEnd = static_cast<std::int64_t>(m_mainFrames - m_emptyEnd) + m_apart;
    m_emptyHead = 0;
    m_headCounted = false;
    m_apart = static_cast<std::int64_t>(m_tailSent) - static_cast<std::int64_t>(m_mainFrames);
    m_exact = m_apartKnown = false;
}

void MixDeck::ProcessMain(float* samples, size_t frames, int sampleRate, const DeckBlock& block, int channels) {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_open || frames == 0 || sampleRate <= 0 || channels < 1 || channels > kMaxChannels) return;
    if (!TakeMainBlock(block, sampleRate, channels)) return;
    SilenceNoSound(samples, frames * static_cast<size_t>(channels));
    // Then exactly, once Windows has taken enough of the new stream to tell (a period or so off until then).
    if (m_aligned && !m_apartKnown && m_otherRate == 0) {
        if (const std::optional<std::int64_t> apart = Apart()) {
            m_apart = *apart;
            m_apartKnown = true;
        }
    }
    // Counted in the deck's frames: those of a stream at another rate for as long as they last.
    const double ratio = m_otherRate == 0 ? 1.0 : static_cast<double>(m_rate) / sampleRate;
    auto counted = [ratio](size_t n) { return static_cast<std::uint64_t>(std::llround(static_cast<double>(n) * ratio)); };
    // Apple's player pads the end of a stream and the start of the next with empty frames: the songs are further
    // apart than the streams.
    const size_t head = block.empty < 0 ? EmptyFrames(samples, frames, channels, false)
                                        : std::min(frames, static_cast<size_t>(block.empty));
    if (m_oldEnd && !m_headCounted) {
        m_emptyHead += counted(head);
        m_headCounted = head < frames;
    }
    m_emptyEnd = head == frames ? m_emptyEnd + counted(frames) : counted(EmptyFrames(samples, frames, channels, true));
    const std::uint64_t first = m_mainFrames;
    if (m_otherRate == 0) {
        const auto width = static_cast<size_t>(channels);
        for (size_t i = 0; i < frames; i++) m_history[(m_mainFrames + i) % m_history.size()] = Mono(samples + i * width);
        m_mainFrames += frames;
    } else {
        m_otherCarry += static_cast<double>(frames) * ratio;
        const double whole = std::floor(m_otherCarry);
        m_mainFrames += static_cast<std::uint64_t>(whole);
        m_otherCarry -= whole;
    }
    if (!m_aligned) {
        m_unmeasured = "its place in the second player's sound was lost";
        return;
    }
    if (!m_exact) m_unmeasured = "Apple's player moved to another stream";
    GainMain(samples, frames, sampleRate, channels, first);
}

// The plan's gains and filters on Apple's stream, whose first frame here is the deck's frame `first`.
void MixDeck::GainMain(float* samples, size_t frames, int sampleRate, int channels, std::uint64_t first) {
    const auto width = static_cast<size_t>(channels);
    const double ratio = static_cast<double>(m_rate) / sampleRate;
    const double scale = m_scale * (m_alignVolume > 0 ? m_volume / m_alignVolume : 1);
    auto place = [&](size_t frame) {
        return static_cast<std::int64_t>(first) + m_apart + std::llround(static_cast<double>(frame) * ratio);
    };
    for (size_t done = 0; done < frames;) {
        const std::int64_t at = place(done);
        const size_t span = UntilPoint(at, std::min(kChunk, frames - done));
        const size_t count =
            std::min(frames - done, std::max<size_t>(1, static_cast<size_t>(std::ceil(static_cast<double>(span) / ratio))));
        const DeckGains from = GainsAt(at);
        const DeckGains to = GainsAt(place(done + count));
        float* chunk = samples + done * width;
        if (from.mainLow != 1 || to.mainLow != 1) {
            m_mainShelf.Run(chunk, count, channels, (from.mainLow + to.mainLow) * 0.5, sampleRate);
        } else {
            m_mainShelf.Clear();
        }
        const bool filtered = from.mainFilter > 0 || to.mainFilter > 0 || from.mainThin > 0 || to.mainThin > 0 ||
                              from.mainLowPass > 0 || to.mainLowPass > 0 || from.mainHighPass > 0 || to.mainHighPass > 0;
        m_mainSweep.Run(chunk, count, channels, from.mainFilter, to.mainFilter, sampleRate);
        for (Sweep& stage : m_mainThin) stage.Run(chunk, count, channels, from.mainThin, to.mainThin, sampleRate);
        if (channels == 2 && sampleRate == m_rate) {
            m_mainRemix.Run(chunk, count, HeardAt(at), HeardAt(place(done + count)), sampleRate);
        }
        m_mainPass[0].RunAt(chunk, count, channels, from.mainLowPass, to.mainLowPass, sampleRate);
        m_mainPass[1].RunAt(chunk, count, channels, from.mainHighPass, to.mainHighPass, sampleRate);
        const bool gated = (from.gate > 0 || to.gate > 0) && !m_gate.beats.empty();
        if (from.main != 1 || to.main != 1 || gated) {
            for (size_t i = 0; i < count; i++) {
                const double t = static_cast<double>(i) / count;
                double gain = Lerp(from.main, to.main, t);
                // Between its stabs B is held out, as far as the gate is up.
                if (gated) {
                    const double stab = StabAt(m_gate, HeardAt(place(done + i)));
                    gain *= 1 - Lerp(from.gate, to.gate, t) * (1 - stab);
                }
                for (size_t c = i * width; c < (i + 1) * width; c++) chunk[c] *= static_cast<float>(gain);
            }
        } else if (m_exact && m_state == Stretch::Off && from.tail == 0 && to.tail == 0 && from.mainLow == 1 &&
                   to.mainLow == 1 && !filtered) {
            Measure(chunk, first + done, count, scale);
        }
        done += count;
    }
}

bool MixDeck::ProcessTail(float* samples, size_t frames, int sampleRate, bool silent, const DeckBlock& block,
                          int channels) {
    std::lock_guard<std::mutex> guard(m_lock);
    const auto width = static_cast<size_t>(std::max(channels, 0));
    auto nothing = [&] {
        if (samples) std::fill_n(samples, frames * width, 0.0f);
        m_tailTime.store(-1, std::memory_order_relaxed);
        return false;
    };
    if (!m_open || frames == 0 || sampleRate != m_rate || channels != m_channels || m_hold == 0) return nothing();
    // A new stream (the second player sought) or a block that cannot be had: what was found no longer holds.
    if (m_tailFeed.Note(block, m_tailSent, m_rate) || !samples) m_aligned = false;
    const std::uint64_t first = m_tailSent;
    m_tailSent += frames;
    if (samples && !silent) SilenceNoSound(samples, frames * width);
    // A block the second player has nothing for is not sound of the song: what waits here covers for it, and the
    // deck stays in step for as long as some is left.
    for (size_t done = 0; samples && !silent && done < frames;) {
        const size_t at = static_cast<size_t>(m_tailFrames % m_hold);
        const size_t count = std::min(frames - done, m_hold - at);
        std::copy_n(samples + done * width, count * width, m_tail.begin() + static_cast<std::ptrdiff_t>(at * width));
        m_tailFrames += count;
        done += count;
    }
    if (!m_aligned) return nothing();
    if (m_loopAt >= 0 && !m_loopHeld) KeepLoop();
    const double scale = m_scale * (m_alignVolume > 0 ? m_volume / m_alignVolume : 1);
    bool heard = false;
    for (size_t done = 0; done < frames;) {
        const std::int64_t at = static_cast<std::int64_t>(first + done);
        const size_t count = UntilPoint(at, UntilEvent(std::min(kChunk, frames - done)));
        const DeckGains from = GainsAt(at);
        const DeckGains to = GainsAt(at + static_cast<std::int64_t>(count));
        const double heardFrom = m_pos;
        const bool there = NextTail(count);  // silence in m_dry when not
        m_heardFrame = at;
        m_heardTime = heardFrom;
        // A short chunk of a stretched song reads a rounded number of frames, and a starved one none: the step of
        // the last full chunk stands.
        if (there && count >= kChunk / 2) m_heardStep = (m_pos - heardFrom) / static_cast<double>(count);
        float* chunk = samples + done * width;
        const bool audible = there && (from.tail > 0 || to.tail > 0);
        const bool sent = there && (from.echoSend > 0 || to.echoSend > 0);
        if ((audible || sent) && (from.tailLow != 1 || to.tailLow != 1)) {
            m_tailShelf.Run(m_dry.data(), count, channels, (from.tailLow + to.tailLow) * 0.5, m_rate);
        } else {
            m_tailShelf.Clear();
        }
        m_tailSweep.Run(m_dry.data(), count, channels, from.tailFilter, to.tailFilter, m_rate);
        for (Sweep& stage : m_tailMuffle) {
            stage.Run(m_dry.data(), count, channels, from.tailMuffle, to.tailMuffle, m_rate);
        }
        m_tailPass[0].RunAt(m_dry.data(), count, channels, from.tailLowPass, to.tailLowPass, m_rate);
        m_tailPass[1].RunAt(m_dry.data(), count, channels, from.tailHighPass, to.tailHighPass, m_rate);
        if (there) m_reverb.Run(m_dry.data(), count, from.reverbSend, to.reverbSend);
        if (audible) {
            const bool ducked = (from.gate > 0 || to.gate > 0) && m_gate.duck > 0 && !m_gate.beats.empty();
            for (size_t i = 0; i < count; i++) {
                const double t = static_cast<double>(i) / count;
                double gain = Lerp(from.tail, to.tail, t) * scale;
                // A dips under each of B's stabs, so that the stab is heard.
                if (ducked) {
                    const double stab = StabAt(m_gate, HeardAt(at + static_cast<std::int64_t>(i)));
                    gain *= 1 - Lerp(from.gate, to.gate, t) * m_gate.duck * stab;
                }
                for (size_t c = i * width; c < (i + 1) * width; c++) chunk[c] = m_dry[c] * static_cast<float>(gain);
            }
            heard = true;
        } else {
            std::fill_n(chunk, count * width, 0.0f);
        }
        // A's echo rings on whatever A does: after its volume, its sound gone, its second player out of sound.
        if (m_echo.Run(m_dry.data(), chunk, count, channels, from, to, scale, m_rate)) heard = true;
        done += count;
    }
    m_tailVoice.store(static_cast<float>(VoiceOutAt(m_voiceOut, m_pos)), std::memory_order_relaxed);
    m_tailTime.store(m_pos, std::memory_order_relaxed);
    return heard;
}

}  // namespace ampify::automix
