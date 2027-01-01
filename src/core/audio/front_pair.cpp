#include "front_pair.hpp"

#include <algorithm>
#include <cmath>

namespace ampify::audio {

namespace {
constexpr float kHeard = 1e-4f;  // -80 dB
}

bool HasMoreThanFrontPair(const float* wide, std::size_t frames, int channels) {
    for (std::size_t frame = 0; frame < frames; frame++, wide += channels) {
        if (std::any_of(wide + 2, wide + channels, [](float sample) { return std::fabs(sample) > kHeard; })) return true;
    }
    return false;
}

void TakeFrontPair(const float* wide, std::size_t frames, int channels, float* stereo) {
    for (std::size_t frame = 0; frame < frames; frame++, wide += channels) stereo = std::copy_n(wide, 2, stereo);
}

void PutFrontPair(const float* stereo, std::size_t frames, int channels, float* wide) {
    for (std::size_t frame = 0; frame < frames; frame++, stereo += 2) {
        wide = std::fill_n(std::copy_n(stereo, 2, wide), channels - 2, 0.0f);
    }
}

}  // namespace ampify::audio
