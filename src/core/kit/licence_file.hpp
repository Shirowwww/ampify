#pragma once

// Apple Music reads every licence of its PlayReady store, one by one, before the first song after a start. Once the
// file has grown large that takes longer than the first part of the song lasts, and the sound stops at about 15 s
// (issue 54). The launcher renames such a file before Apple Music runs, and Apple Music starts a new one. The file is
// only renamed: Ampify never opens it.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>

namespace ampify {

// 3.7 MB took 3 to 5 s to read and 25 MB about 20 s, on two PCs: at 10 MB the first song still plays through.
inline constexpr std::uintmax_t kLicenceFileLimit = 10 * 1024 * 1024;

// Apple Music is held meanwhile, so the search for downloaded songs must stay short.
inline constexpr std::chrono::milliseconds kDownloadSearchBudget{500};

enum class LicenceVerdict { Rename, SettingOff, AgentRuns, Offline, SongsDownloaded, SearchTooLong };

enum class Downloads { None, Found, Unknown };

// Two downloaded songs (AAC, lossless) still played offline without this file, but not every quality was tried, and a
// lost licence comes back online only. So nothing is renamed when there are such songs, when the search for them did not
// end, or without a connection.
LicenceVerdict DecideLicenceFile(bool enabled, bool agentRunning, bool online, Downloads downloads);

const char* DescribeLicenceVerdict(LicenceVerdict verdict);

// The licence store in `folder` when it is past kLicenceFileLimit.
std::optional<std::filesystem::path> LargeLicenceFile(const std::filesystem::path& folder);

// Looks for songs downloaded by Apple Music (.movpkg, .m4p) under `musicFolder`, for `budget` at most.
Downloads FindDownloads(const std::filesystem::path& musicFolder, std::chrono::milliseconds budget);

// Adds .old to the file's name, in place of an earlier .old.
std::error_code SetLicenceFileAside(const std::filesystem::path& file);

}  // namespace ampify
