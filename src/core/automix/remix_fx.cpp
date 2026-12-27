#include "remix_fx.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace ampify::automix {

namespace {

constexpr double kSwitchSeconds = 0.05;  // an effect switched on or off; a setting on its way, to within a tenth
constexpr double kSamePitch = 1e-6;
constexpr double kDust = 1e-15;  // under this a filter's sound is zeroed: never denormals

constexpr int kFilterSteps = 3;  // of the filter to a frame, so that it holds up to 20 kHz
constexpr double kMostResonance = 0.99;
constexpr double kRightHigher = 1.0717735;  // 2^0.1: the right side's cutoff, for width
constexpr double kMostHertz = 20000;

constexpr double kJoinBeats = 0.125;     // a piece fades into its next turn over that long
constexpr double kNewPieceSeconds = 0.02;  // to a tenth of the old piece, once another length is asked
constexpr double kMostPieceBeats = 8;

constexpr double kGateFall = 0.1;  // of its beats: closes from 0.45 to 0.55, opens from 0.95 to 1
constexpr double kGateRise = 0.05;

constexpr double kFlangeSeconds = 0.05;    // at centre 0; a thousandth of it at 1
constexpr double kFlangeSpread = 6.9146;   // ln 1000, as measured

constexpr double kShiftStep = 0.05;  // of a frame, each frame: a beat 10 ms off is in place 0.2 s later

constexpr double kSendSeconds = 0.2;  // the reverb's send on its way, to 1/e of what is left

// The delay's sound loses its lows and its highs: poles and gain at the two rates music comes in, as in the reverb.
struct DelayBand {
    double rate, highPole, lowPole, gain;
};
constexpr DelayBand kDelayBands[2] = {{44100, 0.9880181, 0.1936276, 0.6065941}, {48000, 0.9889438, 0.2359754, 0.5749885}};
constexpr double kDelayFeedback = 0.66;
constexpr double kDelaySoft = 1.0 / 30;  // what goes in is x - x^3 / 30: loud sound is pressed a little

double Glide(double& value, double to, double by) {
    value += (to - value) * by;
    return value;
}

double Clean(double value) { return std::abs(value) < kDust ? 0 : value; }

}  // namespace

void RemixFx::Line::Make(size_t length) {
    size_t size = 1;
    while (size < length) size *= 2;
    frames.assign(size * 2, 0.0f);
    mask = size - 1;
}

RemixFx::RemixFx(int sampleRate, double beatsPerMinute) {
    if (sampleRate <= 0 || !(beatsPerMinute >= 10 && beatsPerMinute <= 600)) return;
    m_rate = sampleRate;
    m_beat = 60.0 / beatsPerMinute * sampleRate;
    m_switch = 1 / (kSwitchSeconds * sampleRate);
    m_glide = 1 - std::exp(-std::numbers::ln10 / (kSwitchSeconds * sampleRate));
    m_sendGlide = 1 - std::exp(-1 / (kSendSeconds * sampleRate));
    m_newPiece = 1 - std::exp(-std::numbers::ln10 / (kNewPieceSeconds * sampleRate));
    m_heard.Make(static_cast<size_t>((kMostPieceBeats + 1) * m_beat) + 8);
    m_flange.Make(static_cast<size_t>(kFlangeSeconds * sampleRate) + 8);
    m_repeat.Make(static_cast<size_t>(4 * m_beat) + 8);
    m_reverb = CombReverb(sampleRate);
    const DelayBand& band = kDelayBands[sampleRate % 11025 == 0 ? 0 : 1];
    m_delayHighPole = std::pow(band.highPole, band.rate / sampleRate);
    m_delayLowPole = std::pow(band.lowPole, band.rate / sampleRate);
    m_delayGain = band.gain * (1 - m_delayLowPole) / (1 - band.lowPole);
}

void RemixFx::Place(double beats) {
    m_shiftTo = beats * m_beat - static_cast<double>(m_at);
    if (m_at == 0) m_shift = m_shiftTo;
}

void RemixFx::Restart() {
    for (Line* line : {&m_heard, &m_flange, &m_repeat}) {
        const size_t written = std::min(m_at * 2, line->frames.size());  // a few milliseconds, at the switch of songs
        std::fill_n(line->frames.begin(), written, 0.0f);
    }
    m_repeats = {};
    m_repeating = false;
    m_at = 0;
}

// A cutoff moves by its logarithm, whether the filter is heard or not.
void RemixFx::Follow(Filter& state, const RemixSettings::Filter& set) {
    if (set.hertz != state.target) {
        state.target = set.hertz;
        state.targetPitch = std::log(set.hertz);
        if (state.tuned < 0) state.pitch = state.targetPitch;
    }
    Glide(state.pitch, state.targetPitch, m_glide);
    Glide(state.damping, 1 - std::min(set.resonance, kMostResonance), m_glide);
}

// Chamberlin's state variable filter, three steps to a frame.
void RemixFx::Filtered(double* frame, Filter& state, const RemixSettings::Filter& set) {
    const double on = state.on.Step(set.on, m_switch);
    if (on > 0) state.rise = std::min(1.0, state.rise + state.riseStep);
    const double out = on * state.rise;
    Follow(state, set);
    if (std::abs(state.pitch - state.tuned) > kSamePitch) {
        state.tuned = state.pitch;
        for (size_t c = 0; c < 2; c++) {
            const double hertz = std::min(std::exp(state.pitch) * (c ? kRightHigher : 1), std::min(kMostHertz, 0.4536 * m_rate));
            state.step[c] = 2 * std::sin(std::numbers::pi * hertz / (kFilterSteps * static_cast<double>(m_rate)));
        }
    }
    for (size_t c = 0; c < 2; c++) {
        double high = 0;
        for (int i = 0; i < kFilterSteps; i++) {
            high = frame[c] * on - state.low[c] - state.damping * state.band[c];
            state.band[c] = Clean(state.band[c] + state.step[c] * high);
            state.low[c] = Clean(state.low[c] + state.step[c] * state.band[c]);
        }
        frame[c] = frame[c] * (1 - on) + (set.high ? high : state.low[c]) * out;
    }
}

// The pieces lie on a grid counted from the start. Switched on, the piece the sound is in plays out, then again and
// again, until another length is asked: that one starts where the first piece started, or as near as its own grid allows.
void RemixFx::Repeated(double* frame, const RemixSettings::Repeater& set) {
    const double on = m_repeats.Step(set.on, m_switch);
    // Once the first piece is heard, the line keeps it: however long it is repeated, nothing is written over it.
    if (!m_repeating || static_cast<double>(m_at) < m_heardTo) {
        float* here = m_heard.At(m_at);
        here[0] = static_cast<float>(frame[0]);
        here[1] = static_cast<float>(frame[1]);
    }
    if (on == 0) {
        m_repeating = false;
        return;
    }
    const double asked = std::min(set.beats, kMostPieceBeats) * m_beat;
    const double piece = m_repeating ? std::min(asked, m_heardTo - m_heardFrom) : asked;  // no longer than what is kept
    if (!m_repeating || piece != m_piece) {
        if (!m_repeating) {
            m_repeatFrom = static_cast<double>(m_at) + kSwitchSeconds * m_rate;
            m_grid = m_shift;
            m_heardFrom = std::floor((m_repeatFrom + m_grid) / piece) * piece - m_grid;
            if (m_heardFrom < -1) {  // it began before the song did, which has nothing there: the next one, whole
                m_heardFrom += piece;
                m_repeatFrom = m_heardFrom + 1;
            }
            m_heardTo = m_heardFrom + piece;
        }
        m_oldPiece = m_piece;
        m_oldFrom = m_pieceFrom;
        m_oldLeft = m_repeating ? 1 : 0;
        m_piece = piece;
        m_pieceFrom = std::floor((m_repeatFrom + m_grid) / piece) * piece - m_grid;
        m_repeating = true;
    }
    auto read = [&](double from, double length, double* out) {
        const double now = static_cast<double>(m_at);
        const double turn = std::floor((now - from) / length);
        const double into = now - from - turn * length;
        const auto back = [&](double turns) { return m_at - static_cast<size_t>(std::llround(std::max(0.0, turns) * length)); };
        const float* a = m_heard.At(back(turn));
        const float* b = m_heard.At(back(turn + 1));
        const double join = std::min(kJoinBeats * m_beat, length / 2);
        const double next = std::max(0.0, (into - (length - join)) / join);
        for (size_t c = 0; c < 2; c++) out[c] = a[c] + (b[c] - a[c]) * next;
    };
    double out[2];
    read(m_pieceFrom, m_piece, out);
    if (m_oldLeft > 1e-6) {
        double old[2];
        read(m_oldFrom, m_oldPiece, old);
        m_oldLeft -= m_oldLeft * m_newPiece;
        for (size_t c = 0; c < 2; c++) out[c] += (old[c] - out[c]) * m_oldLeft;
    }
    for (size_t c = 0; c < 2; c++) frame[c] += (out[c] - frame[c]) * on;
}

void RemixFx::Gated(double* frame, const RemixSettings::Gate& set) {
    const double on = m_gates.Step(set.on, m_switch);
    if (on == 0) return;
    const double place = std::fmod((static_cast<double>(m_at) + m_shift) / m_beat / set.beats, 1.0);
    const double fall = 0.5 - kGateFall / 2;
    double open = place < fall ? 1 : std::max(0.0, 1 - (place - fall) / kGateFall);
    if (place > 1 - kGateRise) open = (place - (1 - kGateRise)) / kGateRise;
    const double gain = 1 - on + on * on * (1 - set.depth * (1 - open));
    frame[0] *= gain;
    frame[1] *= gain;
}

void RemixFx::Flanged(double* frame, const RemixSettings::Flanger& set) {
    const double on = m_flanges.Step(set.on, m_switch);
    if (on > 0) Glide(m_mix, set.mix, m_glide);
    const double way = std::fmod((static_cast<double>(m_at) + m_shift) / m_beat / set.beats, 1.0);  // out by the half, then back
    const double center = std::min(1.0, set.center + set.depth * std::abs(1 - 2 * way));
    const double delay = 1 + kFlangeSeconds * m_rate * std::exp(-kFlangeSpread * center);
    const auto whole = static_cast<size_t>(delay);
    const double x = delay - static_cast<double>(whole);
    // A cubic through four points (Lagrange).
    const double w[4] = {-x * (x - 1) * (x - 2) / 6, (x + 1) * (x - 1) * (x - 2) / 2, -(x + 1) * x * (x - 2) / 2,
                         (x + 1) * x * (x - 1) / 6};
    float* here = m_flange.At(m_at);
    for (size_t c = 0; c < 2; c++) {
        double wet = 0;
        for (size_t i = 0; i < 4; i++) {
            const size_t back = whole + i - 1;
            wet += w[i] * (back == 0 ? frame[c] * on : m_flange.At(m_at - back)[c]);
        }
        here[c] = static_cast<float>(Clean(frame[c] * on + set.feedback * wet));
        frame[c] = frame[c] * (1 - on) + (frame[c] * on + (wet - frame[c] * on) * m_mix) * on;
    }
}

void RemixFx::Delayed(double* frame, const RemixSettings::Delay& set) {
    const double on = m_delays.Step(set.on, m_switch);
    m_level = set.level;
    const auto back = static_cast<size_t>(set.beats * m_beat);
    const float* then = m_repeat.At(m_at - back);
    float* here = m_repeat.At(m_at);
    for (size_t c = 0; c < 2; c++) {
        double* past = m_delayIn[c];
        const double band = m_delayGain * (then[c] - past[1]);
        past[1] = past[0];
        past[0] = then[c];
        m_delayHigh[c] = Clean(m_delayHigh[c] * m_delayHighPole + band);
        m_delayLow[c] = Clean(m_delayLow[c] * m_delayLowPole + m_delayHigh[c]);
        const double in = std::clamp(frame[c] * on + set.feedback * kDelayFeedback * m_delayLow[c], -3.0, 3.0);
        here[c] = static_cast<float>(in - in * in * in * kDelaySoft);
        frame[c] = frame[c] * (1 - on) + (frame[c] * on + m_level * m_delayLow[c]) * on;
    }
}

void RemixFx::Reverbed(double* frame, const RemixSettings::Reverb& set) {
    const double on = m_reverbs.Step(set.on, m_switch);
    const double seconds = set.on ? set.seconds : 1;
    if (seconds != m_seconds) m_reverb.SetTime(m_seconds = seconds);
    Glide(m_send, set.send, m_sendGlide);
    double left = 0, right = 0;
    m_reverb.Run(frame[0] * m_send, frame[1] * m_send, left, right);
    frame[0] += on * set.wet * left;
    frame[1] += on * set.wet * right;
}

void RemixFx::Pass(Effect effect, double* frame, const RemixSettings& set) {
    switch (effect) {
        case Effect::FilterA: return Filtered(frame, m_filters[0], set.filters[0]);
        case Effect::FilterB: return Filtered(frame, m_filters[1], set.filters[1]);
        case Effect::Gate: return Gated(frame, set.gate);
        case Effect::Delay: return Delayed(frame, set.delay);
        case Effect::Flanger: return Flanged(frame, set.flanger);
        case Effect::Reverb: return Reverbed(frame, set.reverb);
    }
}

// After the repeater, the sound goes through the effects in the order they were first switched on.
void RemixFx::Order(const RemixSettings& set) {
    const std::array<std::pair<Effect, bool>, kEffects> all{{{Effect::FilterA, set.filters[0].on},
                                                             {Effect::FilterB, set.filters[1].on},
                                                             {Effect::Gate, set.gate.on},
                                                             {Effect::Flanger, set.flanger.on},
                                                             {Effect::Delay, set.delay.on},
                                                             {Effect::Reverb, set.reverb.on}}};
    for (const auto& [effect, on] : all) {
        const auto used = m_order.begin() + static_cast<std::ptrdiff_t>(m_used);
        if (on && std::find(m_order.begin(), used, effect) == used) m_order[m_used++] = effect;
    }
}

void RemixFx::Run(float* samples, size_t frames, const RemixSettings& settings) {
    if (Empty()) return;
    Order(settings);
    for (size_t f = 0; f < 2; f++) {
        Filter& state = m_filters[f];
        const RemixSettings::Filter& set = settings.filters[f];
        if (state.riseStep == 0 || set.hertz != state.asked || set.resonance != state.askedResonance) {
            state.riseStep = std::max(1e-9, (1 - state.rise) * m_switch);
            state.asked = set.hertz;
            state.askedResonance = set.resonance;
        }
    }
    const auto used = m_order.begin() + static_cast<std::ptrdiff_t>(m_used);
    const bool listens = std::find(m_order.begin(), used, Effect::Reverb) == used;  // the reverb, before it is first on
    if (m_at == 0) m_send = settings.reverb.send;
    const bool heard[2] = {m_filters[0].on.value > 0 || settings.filters[0].on, m_filters[1].on.value > 0 || settings.filters[1].on};
    for (size_t i = 0; i < frames; i++, m_at++) {
        for (size_t f = 0; f < 2; f++) {
            if (!heard[f]) Follow(m_filters[f], settings.filters[f]);
        }
        m_shift += std::clamp(m_shiftTo - m_shift, -kShiftStep, kShiftStep);
        double frame[2] = {samples[i * 2], samples[i * 2 + 1]};
        Repeated(frame, settings.repeater);
        for (size_t n = 0; n < m_used; n++) Pass(m_order[n], frame, settings);
        if (listens) Reverbed(frame, settings.reverb);
        samples[i * 2] = static_cast<float>(frame[0]);
        samples[i * 2 + 1] = static_cast<float>(frame[1]);
    }
}

}  // namespace ampify::automix
