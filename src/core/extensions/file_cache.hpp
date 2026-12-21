#pragma once

// The optional host service behind Ampify.cache (src/core/extensions/host.hpp says how a capability works): JSON values an
// element keeps across runs, one file each, far more of them than Ampify.storage holds, the least used dropped first.
// For what can be fetched again, such as a song's analysis kept so that it is there without a network.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ampify {

// Bytes of cache one element may keep, and the most one value may take.
inline constexpr size_t kCacheQuotaBytes = size_t{32} << 20;
inline constexpr size_t kCacheValueMaxBytes = size_t{1} << 20;

struct CacheHost {
    static constexpr std::string_view kCapabilityName = "storage.cache";
    virtual ~CacheHost() = default;

    virtual std::optional<std::string> ReadCache(const std::string& elementId, const std::string& key) = 0;
    // False when the value could not be written. Values beyond the element's quota go, the least used first.
    virtual bool WriteCache(const std::string& elementId, const std::string& key, const std::string& json) = 0;
    virtual void RemoveCache(const std::string& elementId, const std::string& key) = 0;
};

// The values of one element in `folder`, one file per key named by the key's hash, so that no key reaches outside it.
class FileCache {
public:
    FileCache(std::filesystem::path folder, size_t quotaBytes) : m_folder(std::move(folder)), m_quota(quotaBytes) {}

    // The value, or nullopt. A value read counts as used: it is the last to go when the cache is full.
    std::optional<std::string> Read(std::string_view key) const;
    bool Write(std::string_view key, std::string_view json) const;
    void Remove(std::string_view key) const;

private:
    std::filesystem::path PathOf(std::string_view key) const;
    void Trim() const;

    std::filesystem::path m_folder;
    size_t m_quota;
};

}  // namespace ampify
