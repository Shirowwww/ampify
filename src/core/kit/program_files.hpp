#pragma once

// Replaces the installed programs, for the installer and `ampify update --apply`.

#include <filesystem>
#include <string>
#include <vector>

namespace ampify {

struct ProgramFile {
    std::filesystem::path source;
    std::filesystem::path destination;
};

// Puts every file in place, or none: Windows starts the installed launcher with Apple Music, so a launcher missing or
// cut short would keep Apple Music from starting. All are first copied beside their destination (name.new), then only
// renamed; when one cannot be, those already replaced are put back. A program that runs can be renamed, not
// overwritten: its old file stays as name.old (IsUpdateLeftover) until a later update or the uninstaller removes it.
// Returns the reason it stopped, or an empty text.
std::string ReplaceProgramFiles(const std::vector<ProgramFile>& files);

}  // namespace ampify
