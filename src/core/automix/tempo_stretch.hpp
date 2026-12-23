#pragma once

// Plays interleaved sound (stereo, or Dolby Atmos objects) faster or slower without changing its pitch: Signalsmith Stretch (vendor/signalsmith, MIT)
// behind a small face, so that its templates are compiled once. One thread at a time; nothing is allocated after the
// constructor.

#include <cstddef>
#include <memory>

namespace ampify::automix {

class TempoStretch {
public:
    explicit TempoStretch(int sampleRate, int channels = 2);
    ~TempoStretch();
    TempoStretch(const TempoStretch&) = delete;
    TempoStretch& operator=(const TempoStretch&) = delete;

    // How far the sound that comes out is behind the sound that goes in, in frames, at normal speed.
    int Latency() const;
    // The two parts of it: `InputLatency` frames of the sound that goes in, `OutputLatency` of what comes out. At another
    // speed the first are as many, the second are that many times the speed of what went in.
    int InputLatency() const;
    int OutputLatency() const;

    void Reset();

    // Takes inFrames of interleaved sound and gives outFrames: the speed is inFrames / outFrames, and it is the
    // caller who makes the counts add up to the speed wanted over time.
    void Process(const float* in, size_t inFrames, float* out, size_t outFrames);

private:
    struct Engine;
    std::unique_ptr<Engine> m_engine;
};

}  // namespace ampify::automix
