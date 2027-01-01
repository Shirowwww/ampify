#pragma once

#include <cstddef>

// A song in stereo on an output with more channels (5.1, 7.1): Apple's player opens its stream as wide as the output and
// writes the song into the first two channels, front left and front right. Ampify's steps take interleaved stereo.
namespace ampify::audio {

inline constexpr int kMostChannels = 8;

// Whether a channel past the first two has sound: the song itself is in surround.
bool HasMoreThanFrontPair(const float* wide, std::size_t frames, int channels);

// The first two channels of `wide`, into `frames` of interleaved stereo.
void TakeFrontPair(const float* wide, std::size_t frames, int channels, float* stereo);

// The reverse: `stereo` into the first two channels, silence in the others.
void PutFrontPair(const float* stereo, std::size_t frames, int channels, float* wide);

}  // namespace ampify::audio
