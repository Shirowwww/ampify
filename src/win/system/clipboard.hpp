#pragma once

// The Windows clipboard, behind Ampify.clipboard (src/core/natives/clipboard.hpp) and Ampify.picture.

#include <optional>
#include <string>

namespace ampify::win {

// `owner` is a window of the calling thread: Windows needs one to take the clipboard after emptying it.
bool CopyTextToClipboard(void* owner, const std::string& utf8);
std::optional<std::string> ReadClipboardText();
// The picture as PNG, which keeps it whole, and as a plain bitmap for the programs that read nothing else.
bool CopyPngToClipboard(void* owner, const std::string& png);

}  // namespace ampify::win
