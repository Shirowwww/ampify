#pragma once

// Reads back what WriteZip wrote. Tar.exe cannot: a file name outside the PC's code page (Cyrillic on a French Windows)
// makes it leave the file out and fail, and a backup that saved well could not be put back.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ampify::cli {

struct StoredEntry {
    std::string name;
    std::uint32_t crc = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;  // of its local header
};

// The entries of an archive made by WriteZip. Nothing for any other zip (compressed again by hand, say): tar reads those.
std::optional<std::vector<StoredEntry>> ReadStoredZip(const std::filesystem::path& archive);

// Unpacks those entries in `folder`, each checked against its CRC-32. The caller has checked the names
// (CheckArchiveListing); one that Windows would write under another name is refused here.
bool UnpackStoredZip(const std::filesystem::path& archive, const std::vector<StoredEntry>& entries,
                     const std::filesystem::path& folder, std::string& error);

}  // namespace ampify::cli
