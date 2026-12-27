#pragma once

// The effects a beat mix of Apple Music's AutoMix puts on a song: two filters, a repeater, a gate, a flanger, a delay
// and a reverb, in time with a tempo. What each does to a sound was measured on Apple's AURemixFX, from clicks, noise
// and steady tones sent through it with one setting changed at a time; the code is our own.
//
// Pure C++. Made where allocating is fine; Set and Run on the audio thread.

#include <array>
#include <cstddef>
#include <vector>

#include "comb_reverb.hpp"

namespace ampify::automix {

// What to do to the sound at one moment.
struct RemixSettings {
    struct Filter {
        bool on = false;
        bool high = false;     // a high-pass, or a low-pass
        double hertz = 1000;
        double resonance = 0;  // 0 to 1: a Q of 1 / (1 - resonance)
    };
    struct Repeater {
        bool on = false;
        double beats = 4;  // the length of the piece that is repeated
    };
    struct Gate {
        bool on = false;
        double beats = 1;  // open for the first half of each
        double depth = 1;
    };
    struct Flanger {
        bool on = false;
        double beats = 16;  // of one way out and back
        double mix = 0;
        double feedback = 0;
        double depth = 0;
        double center = 0.5;
    };
    struct Delay {
        bool on = false;
        double beats = 0.75;
        double feedback = 0;
        double level = 0;
    };
    struct Reverb {
        bool on = false;
        double seconds = 1;
        double send = 0;
        double wet = 1;
    };
    std::array<Filter, 2> filters{};
    Repeater repeater;
    Gate gate;
    Flanger flanger;
    Delay delay;
    Reverb reverb;
};

class RemixFx {
public:
    RemixFx() = default;  // no effects: Run does nothing
    RemixFx(int sampleRate, double beatsPerMinute);

    bool Empty() const { return m_rate == 0; }

    // `samples` (interleaved stereo) through the effects, whose beats are counted from the first frame given, or from
    // where Place says.
    void Run(float* samples, size_t frames, const RemixSettings& settings);

    // The next frame is `beats` after the first beat: at once before anything was run, then little by little, so that
    // a place known better later makes no click.
    void Place(double beats);
    // Another song's sound comes next: nothing of the one before is repeated into it, and its place is its own.
    void Restart();

private:
    // On and off over 50 ms: the sound goes into the effect along that ramp and comes out of it along the same one,
    // while the untouched sound leaves in a straight line. In between it is a little quieter, as on Apple's.
    struct Switch {
        double value = 0;
        double Step(bool on, double by) {
            value = on ? (value + by < 1 ? value + by : 1) : (value > by ? value - by : 0);
            return value;
        }
    };
    struct Filter {
        Switch on;
        double target = 0;  // the cutoff asked for, and its logarithm
        double targetPitch = 0;
        double pitch = 0;   // on its way there
        double tuned = -1;  // `step` is for this one
        double damping = 1;
        double rise = 0;  // the first time it is on, it comes in by itself as well: in 50 ms from the last change of what
        double riseStep = 0;  // is asked, so ever more slowly while its cutoff moves
        double asked = 0;
        double askedResonance = 0;
        double step[2] = {0, 0};
        double low[2] = {0, 0};
        double band[2] = {0, 0};
    };
    // One second and more of the sound, to read from at any point.
    struct Line {
        std::vector<float> frames;  // interleaved
        size_t mask = 0;
        void Make(size_t length);
        float* At(size_t frame) { return &frames[(frame & mask) * 2]; }
    };

    enum class Effect { FilterA, FilterB, Gate, Delay, Flanger, Reverb };
    static constexpr size_t kEffects = 6;

    void Order(const RemixSettings& set);
    void Pass(Effect effect, double* frame, const RemixSettings& set);
    void Follow(Filter& state, const RemixSettings::Filter& set);
    void Filtered(double* frame, Filter& state, const RemixSettings::Filter& set);
    void Repeated(double* frame, const RemixSettings::Repeater& set);
    void Gated(double* frame, const RemixSettings::Gate& set);
    void Flanged(double* frame, const RemixSettings::Flanger& set);
    void Delayed(double* frame, const RemixSettings::Delay& set);
    void Reverbed(double* frame, const RemixSettings::Reverb& set);

    int m_rate = 0;
    double m_beat = 0;    // frames
    double m_switch = 0;  // Switch's step
    double m_glide = 0;   // of a value on its way to what is asked, each frame
    double m_delayHighPole = 0;
    double m_delayLowPole = 0;
    double m_delayGain = 0;
    double m_sendGlide = 0;
    size_t m_at = 0;      // frames since the start
    double m_shift = 0;   // more of them since the first beat, and what that is on its way to
    double m_shiftTo = 0;
    double m_grid = 0;    // m_shift as the repeater came on: its pieces keep to it

    std::array<Effect, kEffects> m_order{};
    size_t m_used = 0;

    std::array<Filter, 2> m_filters{};

    Switch m_repeats;
    bool m_repeating = false;
    double m_piece = 0;       // frames of the piece repeated
    double m_pieceFrom = 0;   // where it starts
    double m_oldPiece = 0;    // the one before, while it fades
    double m_oldFrom = 0;
    double m_oldLeft = 0;     // how much of it is left
    double m_newPiece = 0;    // what goes of it each frame
    double m_heardFrom = 0;   // the piece the line keeps
    double m_heardTo = 0;
    double m_repeatFrom = 0;  // when it was switched on, and heard
    Line m_heard;

    Switch m_gates;
    double m_depth = 0;

    Switch m_flanges;
    double m_mix = 0;
    Line m_flange;

    Switch m_delays;
    double m_level = 0;
    double m_delayIn[2][2] = {};
    double m_delayHigh[2] = {};
    double m_delayLow[2] = {};
    Line m_repeat;

    Switch m_reverbs;
    double m_send = 0;
    double m_seconds = 0;
    CombReverb m_reverb;
};

}  // namespace ampify::automix
