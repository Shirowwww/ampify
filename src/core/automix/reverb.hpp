#pragma once

// A long, even reverb for the current song's last seconds, so that an ending that dies away does not leave a hole under
// the next song. A feedback delay network (Jot and Chaigne, 1991): sixteen delay lines, mixed by a Hadamard matrix at
// each turn and turned down by what the decay asks of each line's length. The lengths, the signs and the level are those
// of the macOS system reverb (AUReverb2) at the settings Apple Music's own AutoMix gives it, found from its answer to
// a click: this network gives the same answer to the sample at 48 kHz.
//
// Pure C++. Made where allocating is fine; Run on the audio thread.

#include <array>
#include <cstddef>
#include <vector>

namespace ampify::automix {

class Reverb {
public:
    static constexpr size_t kLines = 16;
    static constexpr double kDecaySeconds = 5;  // to 60 dB down, at every frequency

    Reverb() = default;  // no reverb: Run does nothing
    explicit Reverb(int sampleRate);

    bool Empty() const { return m_store.empty(); }

    // Adds to `samples` (interleaved stereo) the reverb of what they are, sent in at `sendFrom` to `sendTo` along the
    // block. True when what it added is not silence. Without anything sent and nothing left ringing it costs nothing.
    bool Run(float* samples, size_t frames, double sendFrom, double sendTo);

private:
    struct Line {
        size_t start = 0;  // its place in m_store
        size_t length = 0;
        size_t at = 0;
        double gain = 0;   // what is left of a sound after its way through the line
    };

    std::array<Line, kLines> m_lines{};
    std::vector<float> m_store;
    size_t m_longest = 0;
    size_t m_quiet = 0;  // frames in a row with nothing sent and nothing heard
};

}  // namespace ampify::automix
