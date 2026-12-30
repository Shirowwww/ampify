#pragma once

// Reads back what WriteZip and tools/pack.py write, without a program to start. Tar.exe also fails on a file name
// outside the PC's code page (Cyrillic on a French Windows): a backup that saved well could not be put back.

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

// The entries of an archive made of stored regular files only. Nothing for any other zip (compressed, with a link).
std::optional<std::vector<StoredEntry>> ReadStoredZip(const std::filesystem::path& archive);

// Unpacks those entries in `folder`, each checked against its CRC-32. Refuses a name that would leave the
// folder, one that Windows would write under another name, and one already there.
bool UnpackStoredZip(const std::filesystem::path& archive, const std::vector<StoredEntry>& entries,
                     const std::filesystem::path& folder, std::string& error);

}  // namespace ampify::cli
