#include "zip_reader.hpp"

#include <fstream>
#include <string_view>
#include <system_error>

#include "../core/base/text_util.hpp"
#include "archive.hpp"
#include "zip_writer.hpp"

namespace ampify::cli {

namespace {

constexpr std::uint32_t kLocalSignature = 0x04034B50;
constexpr std::uint32_t kCentralSignature = 0x02014B50;
constexpr std::uint32_t kEndSignature = 0x06054B50;
constexpr std::uint32_t kUtf8Names = 0x0800;
constexpr std::uint32_t kFileType = 0170000;  // of a Unix mode
constexpr std::uint32_t kRegularFile = 0100000;
constexpr std::size_t kLocalSize = 30;
constexpr std::size_t kCentralSize = 46;
constexpr std::size_t kEndSize = 22;

std::uint32_t Get(std::string_view bytes, std::size_t at, int count) {
    std::uint32_t value = 0;
    for (int i = count - 1; i >= 0; i--) value = (value << 8) | static_cast<unsigned char>(bytes[at + i]);
    return value;
}

// `count` bytes from `at`, or nothing when the file is shorter.
std::optional<std::string> BytesAt(std::ifstream& in, std::uint64_t at, std::size_t count) {
    std::string bytes(count, '\0');
    in.clear();
    in.seekg(static_cast<std::streamoff>(at));
    if (!in.read(bytes.data(), static_cast<std::streamsize>(count))) return std::nullopt;
    return bytes;
}

// One line of the directory at `at`, which moves to the next. Nothing when WriteZip would not have written it.
std::optional<StoredEntry> NextEntry(std::string_view directory, std::size_t& at) {
    if (directory.size() - at < kCentralSize || Get(directory, at, 4) != kCentralSignature) return std::nullopt;
    const std::string_view head = directory.substr(at, kCentralSize);
    const std::uint32_t nameSize = Get(head, 28, 2);
    const bool stored = Get(head, 8, 2) == kUtf8Names && Get(head, 10, 2) == 0 && Get(head, 20, 4) == Get(head, 24, 4);
    const bool regular = (Get(head, 38, 4) >> 16 & kFileType) == kRegularFile;  // not a link
    const bool plain = regular && Get(head, 30, 2) == 0 && Get(head, 32, 2) == 0;  // no extra field, no comment
    if (!stored || !plain || directory.size() - at - kCentralSize < nameSize) return std::nullopt;
    StoredEntry entry{std::string(directory.substr(at + kCentralSize, nameSize)), Get(head, 16, 4), Get(head, 24, 4), Get(head, 42, 4)};
    at += kCentralSize + nameSize;
    return entry;
}

bool UnpackEntry(std::ifstream& in, const StoredEntry& entry, const std::filesystem::path& target) {
    const std::optional<std::string> head = BytesAt(in, entry.offset, kLocalSize);
    if (!head || Get(*head, 0, 4) != kLocalSignature) return false;
    const std::uint64_t start = std::uint64_t{entry.offset} + kLocalSize + Get(*head, 26, 2) + Get(*head, 28, 2);
    const std::optional<std::string> data = BytesAt(in, start, entry.size);
    if (!data || Crc32(*data) != entry.crc) return false;
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    std::ofstream out(target, std::ios::binary);
    out.write(data->data(), static_cast<std::streamsize>(data->size()));
    out.close();
    return static_cast<bool>(out);
}

}  // namespace

std::optional<std::vector<StoredEntry>> ReadStoredZip(const std::filesystem::path& archive) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(archive, ec);
    std::ifstream in(archive, std::ios::binary);
    if (ec || !in || size < kEndSize) return std::nullopt;
    const std::optional<std::string> end = BytesAt(in, size - kEndSize, kEndSize);
    if (!end || Get(*end, 0, 4) != kEndSignature) return std::nullopt;
    const std::uint32_t count = Get(*end, 10, 2);
    const std::uint64_t directorySize = Get(*end, 12, 4);
    const std::uint64_t directoryStart = Get(*end, 16, 4);
    if (directoryStart + directorySize != size - kEndSize) return std::nullopt;
    const std::optional<std::string> directory = BytesAt(in, directoryStart, static_cast<std::size_t>(directorySize));
    if (!directory) return std::nullopt;
    std::vector<StoredEntry> entries;
    std::size_t at = 0;
    while (entries.size() < count) {
        std::optional<StoredEntry> entry = NextEntry(*directory, at);
        if (!entry || std::uint64_t{entry->offset} + entry->size > directoryStart) return std::nullopt;
        entries.push_back(std::move(*entry));
    }
    return entries;
}

bool UnpackStoredZip(const std::filesystem::path& archive, const std::vector<StoredEntry>& entries,
                     const std::filesystem::path& folder, std::string& error) {
    std::ifstream in(archive, std::ios::binary);
    std::error_code ec;
    const std::filesystem::path root = std::filesystem::absolute(folder, ec);
    for (const StoredEntry& entry : entries) {
        std::string reason;
        if (!IsSafeArchiveEntry(entry.name, reason)) {
            error = "archive refused: " + reason;
            return false;
        }
        const std::filesystem::path target = (root / Utf8ToPath(entry.name)).make_preferred();
        // "nul", or a name that ends in a dot or a space.
        if (std::filesystem::absolute(target, ec) != target || std::filesystem::exists(target, ec)) {
            error = "name refused in the archive: " + entry.name;
            return false;
        }
        if (!UnpackEntry(in, entry, target)) {
            error = "cannot unpack: " + entry.name;
            return false;
        }
    }
    return true;
}

}  // namespace ampify::cli
