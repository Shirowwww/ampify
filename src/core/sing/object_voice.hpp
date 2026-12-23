#pragma once

// The voice inside each object of a Dolby Atmos song. The model hears a stereo fold of the objects; what it finds there
// is turned into one mask over time and frequency, the voice's share of the fold, and that share of every object is its
// voice. One mask for all: an object keeps its own reverb and place, and the model runs once, not once per object.

#include <complex>
#include <cstddef>
#include <memory>
#include <vector>

#include "real_fft.hpp"

namespace ampify::sing {

class ObjectVoice {
public:
    static constexpr size_t kSize = 4096;  // left 3 dB less of the difference from stereo Sing than 2048
    static constexpr size_t kHop = kSize / 4;
    static constexpr size_t kLatency = kSize;  // frames from a sound to its voice

    explicit ObjectVoice(size_t objects);
    ObjectVoice(const ObjectVoice&) = delete;
    ObjectVoice& operator=(const ObjectVoice&) = delete;

    void Reset();
    // `frames` more of each: `objects` interleaved, `fold` and `vocals` stereo, all of the same moment. `voices`, as
    // `objects`: the voice of what came in kLatency frames before, silence at first.
    void Process(const float* objects, const float* fold, const float* vocals, size_t frames, float* voices);

private:
    using Bins = std::vector<std::complex<float>>;

    void Window();
    void Transform(const std::vector<float>& time, Bins& bins);
    void Share();

    size_t m_objects;
    std::unique_ptr<RealFft> m_fft;
    std::vector<float> m_hann;
    std::vector<float> m_windowed;
    std::vector<std::vector<float>> m_in;   // per object, the last kSize frames
    std::vector<std::vector<float>> m_out;  // per object, overlapped voices, the next kHop finished
    std::vector<float> m_fold[2];
    std::vector<float> m_vocals[2];
    size_t m_at = 0;  // frames of the open hop already in
    Bins m_foldBins[2];
    Bins m_vocalBins[2];
    Bins m_bins;
    std::vector<float> m_share;     // the voice's, per bin; bin 0 is DC alone
    float m_nyquistShare = 0;
};

}  // namespace ampify::sing
