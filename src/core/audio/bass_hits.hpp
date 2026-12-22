#pragma once

// The hits of the bass in a stream of samples: kick drums and bass notes that start. Read on the samples, every 10 ms,
// and not on the bands of the analysis: those come 16 to 20 times a second, and a held bass note fills them, which hid
// the kicks played over it.

#include <array>
#include <cstddef>
#include <cstdint>

namespace ampify::audio {

struct BassHit {
    std::uint64_t count = 0;  // hits since the start: a new value is a new hit
    float force = 0;          // 0 to 1, against the strongest hits lately
    double seconds = 0;       // audio time of the hit since the last Restart
};

class BassHits {
public:
    void Restart(double sampleRate);  // Last().count goes on
    void Push(float sample);
    const BassHit& Last() const { return m_last; }

private:
    // A second-order section, its state in `z`.
    struct Section {
        std::array<double, 5> c{};
        std::array<double, 2> z{};
        double Run(double x);
    };
    static constexpr std::size_t kLook = 4;  // steps a rise is measured over
    struct Band {
        std::array<Section, 4> sections;
        std::size_t used = 0;
        double sum = 0;
        double level = 0;
        std::array<double, kLook> before{};
    };

    void Step();

    double m_rate = 0;
    std::size_t m_step = 0;  // samples in 10 ms
    std::size_t m_filled = 0;
    std::uint64_t m_steps = 0;
    Band m_sub;   // under 60 Hz: the long bass notes
    Band m_kick;  // 60 to 140 Hz: where a kick stands out of them
    double m_usual = 0;
    double m_strong = 0;
    double m_since = 1;
    BassHit m_last;
};

}  // namespace ampify::audio
