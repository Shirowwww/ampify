#pragma once

// The line under the Lossless badge's title, such as "ALAC 24 bits/48 kHz" in French. Apple Music has two forms of it in
// each language, with and without the bits, and uses the short one when it was not told them.

#include <optional>
#include <string>
#include <string_view>

namespace ampify {

// Apple's `shown` line, written in its `shortForm` ("ALAC %1$S kHz"), said again in its `longForm`
// ("ALAC %2$S bits/%1$S kHz") with `bits`: the same words and the same rate. Nullopt when `shown` is no short line.
std::optional<std::string> QualityLineWithBits(std::string_view shown, std::string_view shortForm,
                                               std::string_view longForm, int bits);

}  // namespace ampify
