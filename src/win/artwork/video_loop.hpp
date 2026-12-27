#pragma once

// A short video turned into an image that loops, behind LoopHost (src/core/extensions/image_host.hpp): Media Foundation
// reads the video a frame at a time, WIC writes the GIF (gif_writer.cpp) and libwebp the WebP (webp_writer.cpp).

#include <optional>
#include <string>

#include "../../core/extensions/image_host.hpp"

namespace ampify::win {

// Any thread: it joins the multithreaded COM apartment for the call when the thread has none. Media Foundation is
// loaded at the first call, so that a Windows edition without it ("N") only loses these images, with the reason.
std::optional<std::string> LoopFromVideoWithMf(const std::string& video, const LoopHost::Options& options,
                                              std::string* error);

}  // namespace ampify::win
