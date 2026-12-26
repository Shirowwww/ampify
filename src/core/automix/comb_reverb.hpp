#pragma once

// The reverb of RemixFx: a few first reflections of each side, then seven comb filters in parallel (Schroeder, 1962)
// spread to both sides by four all-passes each. Every length, gain and filter was found from what the reverb of Apple's
// AURemixFX answers to a click, and gives the same answer 55 dB down.
//
// Pure C++. Made where allocating is fine; Run on the audio thread.

#include <array>
#include <cstddef>
#include <vector>

namespace ampify::automix {

class CombReverb {
public:
    CombReverb() = default;  // no reverb: Run does nothing
    explicit CombReverb(int sampleRate);

    bool Empty() const { return m_store.empty(); }
    void SetTime(double seconds);  // to 60 dB down

    // The reverb of one frame.
    void Run(double left, double right, double& outLeft, double& outRight);
    void Clear();

    static constexpr size_t kCombs = 7;
    static constexpr size_t kAllPasses = 4;
    static constexpr size_t kReflections = 5;

private:
    struct Line {
        size_t start = 0;
        size_t length = 0;
        size_t at = 0;
        double gain = 0;
    };
    // Two poles and two zeros, transposed.
    struct Section {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double s1 = 0, s2 = 0;
        double Run(double in);
    };
    static constexpr size_t kLateSections = 4;
    static constexpr size_t kEarlySections = 2;

    double& Past(const Line& line, size_t back);

    int m_rate = 0;
    std::array<std::array<Section, kEarlySections>, 2> m_early{};
    std::array<Section, kLateSections> m_late{};
    std::array<Line, 2> m_reflected{};
    std::array<std::array<size_t, kReflections>, 2> m_taps{};
    Line m_wait{};
    std::array<Line, kCombs> m_combs{};
    std::array<std::array<Line, kAllPasses>, 2> m_spread{};
    std::vector<double> m_store;
};

}  // namespace ampify::automix
