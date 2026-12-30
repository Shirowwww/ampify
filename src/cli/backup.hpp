#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <filesystem>

#include "kit.hpp"

namespace ampify {

// Configuration: the settings, the layout files and the four element folders. Everything adds what the elements saved
// (play history, statistics, bookmarks): the backups made before a removal or a profile leave it out, or going back on
// a theme would take back a week of listening.
enum class BackupScope { Configuration, Everything };

// A snapshot of the user's kit, copied into backups\<yyyymmdd-hhmmss>\. Binaries are never part of it, and the Apple
// Music package is never read. Returns the snapshot's name.
std::optional<std::string> CreateBackup(const KitLayout& kit, std::string& error,
                                        BackupScope scope = BackupScope::Configuration);

// Snapshot names, oldest first. Names sort chronologically because of their format.
std::vector<std::string> ListBackups(const KitLayout& kit);

// Copies a file or a folder tree, one entry at a time. Symbolic links are skipped, so a link cannot pull files in
// from elsewhere.
bool CopyTree(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error);

class KitSwap;

// Adds to `swap` what the element will find at its next start in place of what it saved (SavedDataToPutBack).
bool StageSavedData(const KitLayout& kit, std::string_view id, std::string_view json, KitSwap& swap, std::string& error);

// Puts a snapshot back in place, whole or not at all. Takes a snapshot of the current state first, of the same scope,
// so the restore can be undone: returns its name, which `error` gives too when the restore stops after it.
std::optional<std::string> RestoreBackup(const KitLayout& kit, std::string_view name, std::string& error);

}  // namespace ampify
