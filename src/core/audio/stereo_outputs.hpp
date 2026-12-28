#pragma once

// The audio outputs where Dolby Atmos songs play in stereo (apple.atmos.<output> = stereo, issue #52): headphones and
// speakers rarely want the same. src/win/audio/output_stereo.cpp follows Windows' output and asks Apple's player.

#include <set>
#include <string>
#include <string_view>

#include "../base/settings.hpp"

namespace ampify::audio {

// An output's name in the settings: the last part of Windows' id for it, "{0.0.0.00000000}.{GUID}", without braces and
// in lower case. Empty for an id written another way.
std::string OutputKey(std::string_view endpointId);

// The outputs set to stereo, as OutputKey names them.
std::set<std::string> StereoOutputs(const Settings& settings);

}  // namespace ampify::audio
