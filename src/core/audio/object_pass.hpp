#pragma once

#include <cstddef>
#include <span>
#include <unordered_map>
#include <vector>

#include "gain_ramp.hpp"
#include "k_weighting.hpp"

namespace ampify::audio {

// One spatial audio object's mono buffer for the current update pass. `key` identifies the object
// across passes, such as its address.
struct ObjectBuffer {
    const void* key = nullptr;
    float* samples = nullptr;  // `frames` mono float32 samples: read, then gained in place
};

// What a pass measured, before its gain: the power of all objects summed frame by frame, and the peak.
struct PassLevels {
    std::vector<double> framePower;
    float peak = 0;
};

// Metering and gain of Dolby Atmos spatial objects, one update pass at a time. Each object is one
// channel of weight 1 in BS.1770 terms, so the summed power is the loudness of the whole mix.
class ObjectPass {
public:
    static constexpr size_t kMaxObjects = 256;
    static constexpr double kUnknownVolume = 0.25;

    // `fadeIn`: the stream's first frames fade in whatever the gain (the leveler on). Without it, only while the pass
    // gains its objects. `playerVolume`: what the renderer brings the stream down to, which sets how much it starts
    // too loud.
    explicit ObjectPass(double sampleRate, bool fadeIn = false, double playerVolume = kUnknownVolume);

    // Meters every object, then applies the gain eased towards `targetLinear`, then `stage` when one is given
    // (Ampify's equalizer, keyed by object), then the knee. A buffer is read before it is gained, so the
    // measurement never sees the gain. The stream's first frames fade in (FadeIn) as the constructor says.
    const PassLevels& Process(std::span<const ObjectBuffer> objects, size_t frames, double targetLinear,
                              SampleStage* stage = nullptr);

private:
    // Lowers the start of `m_curve`, from frame `m_elapsed` on, while the stream is in its first kFadeInSeconds.
    // False when no frame of this block falls in that time.
    bool FadeIn(size_t frames);

    double m_sampleRate;
    bool m_fadeIn;
    double m_playerVolume;
    size_t m_elapsed = 0;  // frames this pass has processed since the stream was opened
    GainRamp m_ramp;
    std::vector<float> m_curve;
    std::unordered_map<const void*, KWeighting> m_filters;  // per object: the filter state carries over
    PassLevels m_levels;
};

}  // namespace ampify::audio
