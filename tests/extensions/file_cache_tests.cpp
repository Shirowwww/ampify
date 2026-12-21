// Ampify.cache (src/core/extensions/file_cache.*): values kept in their own files, the least used dropped once over the quota.

#include <chrono>
#include <filesystem>
#include <string>
#include <utility>

#include "../../src/core/extensions/file_cache.hpp"
#include "../../src/core/base/md5.hpp"
#include "../fake_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;
using ampify::FileCache;

size_t FilesIn(const fs::path& folder) {
    size_t count = 0;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) count++;
    return count;
}

// A host whose cache is a folder, as the Windows host's is.
struct CachingHost : ampify::test::FakeHost, ampify::CacheHost {
    ampify::test::ScratchDir dir{"cache-host"};

    FileCache Of(const std::string& elementId) { return FileCache(dir.path() / elementId, ampify::kCacheQuotaBytes); }
    std::optional<std::string> ReadCache(const std::string& elementId, const std::string& key) override {
        return Of(elementId).Read(key);
    }
    bool WriteCache(const std::string& elementId, const std::string& key, const std::string& json) override {
        return Of(elementId).Write(key, json);
    }
    void RemoveCache(const std::string& elementId, const std::string& key) override { Of(elementId).Remove(key); }
    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<ampify::CacheHost>(name, this)) return found;
        return FakeHost::QueryCapability(name);
    }
};

}  // namespace

TEST_CASE(FileCache_KeepsValuesInFilesNamedByTheirKeysHash) {
    ampify::test::ScratchDir dir("file-cache");
    FileCache cache(dir.path() / "automix", 1 << 20);
    CHECK(!cache.Read("song:1"));
    CHECK(cache.Write("song:1", R"({"bpm":120})"));
    CHECK(cache.Write("../../escape", "1"));
    CHECK(cache.Read("song:1") == std::optional<std::string>(R"({"bpm":120})"));
    CHECK(FilesIn(dir.path() / "automix") == 2);
    CHECK(FilesIn(dir.path()) == 1);  // nothing written outside the element's folder
    cache.Remove("song:1");
    CHECK(!cache.Read("song:1"));
}

TEST_CASE(FileCache_DropsTheLeastUsedOnceOverItsQuota) {
    ampify::test::ScratchDir dir("file-cache-quota");
    FileCache cache(dir.path(), 1000);
    const std::string value(300, '1');
    CHECK(cache.Write("a", value));
    CHECK(cache.Write("b", value));
    CHECK(cache.Write("c", value));
    // Ages set by hand: the file clock is too coarse on some systems to tell writes a moment apart.
    const auto now = fs::file_time_type::clock::now();
    for (const auto& [key, age] : {std::pair{"a", 30}, std::pair{"b", 20}, std::pair{"c", 10}}) {
        std::error_code error;
        fs::last_write_time(dir.path() / (ampify::Md5Hex(key) + ".json"), now - std::chrono::minutes(age), error);
    }
    CHECK(cache.Read("a"));  // read: now the most recently used
    CHECK(cache.Write("d", value));
    // The least used went first, down to three quarters of the quota: b, then c, written after a but read before it.
    CHECK(!cache.Read("b"));
    CHECK(!cache.Read("c"));
    CHECK(cache.Read("a"));
    CHECK(cache.Read("d"));
}

TEST_CASE(FileCache_RefusesAValueLargerThanItsQuota) {
    ampify::test::ScratchDir dir("file-cache-large");
    FileCache cache(dir.path(), 100);
    CHECK(!cache.Write("big", std::string(200, '1')));
    CHECK(FilesIn(dir.path()) == 0);
}

TEST_CASE(Cache_KeepsJsonValuesAcrossRunsWithTheStoragePermission) {
    ampify::test::ElementFixture<CachingHost> f;
    const std::string main = R"(
        const seen = Ampify.cache.get("song:7", null);
        Ampify.log(seen ? "kept " + seen.bpm : "new");
        if (!seen) Ampify.log("written " + Ampify.cache.set("song:7", { bpm: 98 }));
    )";
    auto first = f.Make({.id = "mixer", .permissions = R"("storage")"}, main);
    CHECK(first->Start());
    CHECK(f.Logged("new") && f.Logged("written true"));
    first->Stop();
    auto second = f.Make({.id = "mixer", .permissions = R"("storage")"}, main);
    CHECK(second->Start());
    CHECK(f.Logged("kept 98"));
}

TEST_CASE(Cache_IsRefusedWithoutStorageAndEmptyOnAHostWithoutIt) {
    ampify::test::ElementFixture<CachingHost> f;
    auto refused = f.Make({.id = "nocache", .permissions = ""}, R"(Ampify.cache.get("a");)");
    CHECK(!refused->Start());
    CHECK(refused->lastError().find("PermissionDenied") != std::string::npos);

    ampify::test::ElementFixture<> plain;
    auto element = plain.Make({.id = "plain", .permissions = R"("storage")"},
                              R"(Ampify.log("set " + Ampify.cache.set("a", 1) + " get " + Ampify.cache.get("a", 5));)");
    CHECK(element->Start());
    CHECK(plain.Logged("set false get 5"));
}
