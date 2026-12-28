#pragma once

// Draws the pictures of Ampify.picture (src/core/ui/picture.hpp) with Direct2D and DirectWrite, off screen, as PNG.

#include <optional>
#include <string>
#include <vector>

#include "../../core/ui/picture.hpp"

namespace ampify::win {

// `images` are the files of the picture's images, by item; one that is empty or unreadable is left out. Any thread.
std::optional<std::string> PaintPicture(const Picture& picture, const std::vector<std::string>& images, std::string* error);

}  // namespace ampify::win
