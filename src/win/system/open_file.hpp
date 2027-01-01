#pragma once

// Windows' "Open" window, behind Ampify.fs.openText (src/core/natives/fs.hpp).

#include <optional>
#include <string>

#include "../../core/natives/fs.hpp"

namespace ampify::win {

// Shows the window over the app's and reads the file the user picks. A thread without COM, held until the window closes;
// one window at a time.
std::optional<OpenFileHost::File> PickFile(const OpenFileHost::Options& options, std::string* error);

}  // namespace ampify::win
