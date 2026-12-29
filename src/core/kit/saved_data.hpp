#pragma once

// What the elements saved (Ampify.storage), one JSON object per element in the kit's storage folder: the play history,
// the listening statistics, the bookmarks. Shared by the host that keeps it, the backups and the exports.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify {

inline constexpr std::string_view kStorageFolder = "storage";

// What `ampify import` and `ampify restore --backup` print before the name of the backup they made first. The settings
// page reads it back to offer Undo.
inline constexpr std::string_view kBackedUpAs = "Previous state backed up: ";

// storage\<id>.json.
std::filesystem::path SavedDataFile(const std::filesystem::path& kit, std::string_view id);

// The elements that saved something, in name order.
std::vector<std::string> SavedDataIds(const std::filesystem::path& kit);

// What the element saved, or what was put back and waits for its next start. Nothing for a missing or damaged file.
std::optional<std::string> ReadSavedData(const std::filesystem::path& kit, std::string_view id);

// True for a key that never leaves this computer: a session or a token (docs/extensions/api.md, Ampify.storage).
bool IsPrivateStorageKey(std::string_view key);

// `json` without its private keys, for an export.
std::string WithoutPrivateData(std::string_view json);

// Puts `json` in place of what the element saved, at its next start: a running element holds its own copy and would
// write it over the file. The private keys of this computer stay where `json` has none.
bool PutBackSavedData(const std::filesystem::path& kit, std::string_view id, std::string_view json, std::string& error);

// Takes what PutBackSavedData left for the element, before it reads its storage.
void TakePutBackData(const std::filesystem::path& kit, std::string_view id);

}  // namespace ampify
