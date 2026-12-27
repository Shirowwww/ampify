#include "file_cache.hpp"

#include <algorithm>
#include <cstdint>
#include <system_error>
#include <vector>

#include "../base/md5.hpp"
#include "../base/text_util.hpp"

namespace ampify {

namespace fs = std::filesystem;

namespace {

// Once over its quota, the cache drops values until it holds this share of it, so that it is not trimmed at each write.
constexpr size_t kTrimToPercent = 75;

struct Entry {
    fs::path path;
    fs::file_time_type used;
    uintmax_t size = 0;
};

std::vector<Entry> EntriesOf(const fs::path& folder, uintmax_t& total) {
    std::vector<Entry> entries;
    total = 0;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".json" || !it->is_regular_file(error)) continue;
        Entry entry{it->path(), it->last_write_time(error), it->file_size(error)};
        if (error) {
            error.clear();
            continue;
        }
        total += entry.size;
        entries.push_back(std::move(entry));
    }
    return entries;
}

}  // namespace

fs::path FileCache::PathOf(std::string_view key) const { return m_folder / (Md5Hex(key) + ".json"); }

std::optional<std::string> FileCache::Read(std::string_view key) const {
    const fs::path path = PathOf(key);
    // Most first questions find nothing, and a value lost for once is only fetched again: not worth ReadWholeFile's look
    // at the whole folder for one being replaced.
    std::error_code error;
    if (!fs::exists(path, error)) return std::nullopt;
    std::optional<std::string> text = ReadWholeFile(path);
    if (text) fs::last_write_time(path, fs::file_time_type::clock::now(), error);  // used: the last to go
    return text;
}

bool FileCache::Write(std::string_view key, std::string_view json) const {
    if (json.size() > kCacheValueMaxBytes || json.size() > m_quota) return false;
    std::error_code error;
    fs::create_directories(m_folder, error);
    if (WriteFileAtomically(PathOf(key), json) != WriteResult::Written) return false;
    Trim();
    return true;
}

void FileCache::Remove(std::string_view key) const {
    std::error_code error;
    fs::remove(PathOf(key), error);
}

void FileCache::Trim() const {
    uintmax_t total = 0;
    std::vector<Entry> entries = EntriesOf(m_folder, total);
    if (total <= m_quota) return;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.used < b.used; });
    const uintmax_t target = m_quota / 100 * kTrimToPercent;
    for (const Entry& entry : entries) {
        if (total <= target) break;
        std::error_code error;
        if (fs::remove(entry.path, error)) total -= entry.size;
    }
}

}  // namespace ampify
