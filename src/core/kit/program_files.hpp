#pragma once

// Replaces the installed programs, for the installer and `ampify update --apply`, and the folder of an element.

#include <filesystem>
#include <string>
#include <vector>

namespace ampify {

struct ProgramFile {
    std::filesystem::path source;
    std::filesystem::path destination;
};

// What the installer copies from `source`, an extracted package, to `target`: InstalledFiles(), and the text files the
// package has. A file that already is its own destination, as when the installed copy runs again, is left out.
std::vector<ProgramFile> FilesToInstall(const std::filesystem::path& source, const std::filesystem::path& target);

// Puts every file in place, or none: Windows starts the installed launcher with Apple Music, so a launcher missing or
// cut short would keep Apple Music from starting. All are first copied beside their destination (name.new), then only
// renamed; when one cannot be, those already replaced are put back. A program that runs can be renamed, not
// overwritten: its old file stays as name.old (IsUpdateLeftover) until a later update or the uninstaller removes it.
// Returns the reason it stopped, or an empty text.
std::string ReplaceProgramFiles(const std::vector<ProgramFile>& files);

// Moves the folder `staged` to `destination`, on the same drive. The folder that was there is kept beside it until the
// new one is in place, and comes back when that fails.
bool ReplaceFolder(const std::filesystem::path& staged, const std::filesystem::path& destination, std::string& error);

}  // namespace ampify
