// Natives of the module storage (src/core/prelude/storage.cpp): one JSON object per element, kept by the host, within
// kStorageQuotaBytes. Permission: storage.

#include <map>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../extensions/file_cache.hpp"
#include "../base/json.hpp"

namespace ampify::natives {

namespace {

std::map<std::string, std::string> ParseStorage(const std::optional<std::string>& text) {
    std::map<std::string, std::string> values;
    if (!text) return values;
    std::optional<Json> root = Json::Parse(*text);
    if (!root || !root->AsObject()) return values;
    for (const auto& [key, value] : *root->AsObject()) values[key] = value.Dump();
    return values;
}

// The size DumpStorage would give once `key` holds `raw`, counted without writing it out.
size_t StorageSizeWith(const std::map<std::string, std::string>& values, const std::string& key,
                       const std::string& raw) {
    size_t size = 2 + Json(key).Dump().size() + 1 + raw.size();  // the braces and the new member
    for (const auto& [name, value] : values) {
        if (name != key) size += 1 + Json(name).Dump().size() + 1 + value.size();  // a comma before each other one
    }
    return size;
}

std::string DumpStorage(const std::map<std::string, std::string>& values) {
    std::string out = "{";
    bool first = true;
    for (const auto& [key, raw] : values) {
        if (!first) out += ',';
        first = false;
        out += Json(key).Dump() + ':' + raw;
    }
    return out + '}';
}

// Whether the last write failed, as when an antivirus or a backup holds the file: the next one carries everything, and
// there is one more when the element stops.
struct UnsavedStorage {
    bool yes = false;
};

struct StorageNatives : ScriptBridge {
    static void Persist(ScriptExtension* ext) {
        State<UnsavedStorage>(ext).yes = !HostOf(ext).WriteStorage(ext->id(), DumpStorage(StorageOf(ext)));
    }

    static void PersistUnsaved(ScriptExtension* ext) {
        if (State<UnsavedStorage>(ext).yes) Persist(ext);
    }

    AMPIFY_NATIVE(StorageGet) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "storage", &failure)) return failure;
        auto& storage = StorageOf(ext);
        auto found = storage.find(String(ctx, argc, argv, 0).value_or(""));
        if (found == storage.end()) return JS_UNDEFINED;
        return JS_NewStringLen(ctx, found->second.data(), found->second.size());
    }

    AMPIFY_NATIVE(StorageSet) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "storage", &failure)) return failure;
        std::string key = String(ctx, argc, argv, 0).value_or("");
        std::string raw = String(ctx, argc, argv, 1).value_or("");
        if (key.empty() || key.size() > 128) return Throw(ctx, "TypeError", "invalid storage key");
        // Checked, not built: the file must read back at the next start. A large value written every few seconds (the
        // listening statistics) was parsed in full each time (profile of 05/12/2026).
        if (!Json::Valid(raw)) return Throw(ctx, "TypeError", "storage value is not JSON");
        if (StorageSizeWith(StorageOf(ext), key, raw) > kStorageQuotaBytes) {
            return Throw(ctx, "QuotaExceeded", "storage full: " + std::to_string(kStorageQuotaBytes) + " bytes at most");
        }
        StorageOf(ext)[key] = std::move(raw);
        Persist(ext);
        return JS_UNDEFINED;
    }

    AMPIFY_NATIVE(StorageRemove) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "storage", &failure)) return failure;
        if (StorageOf(ext).erase(String(ctx, argc, argv, 0).value_or("")) > 0) Persist(ext);
        return JS_UNDEFINED;
    }

    AMPIFY_NATIVE(StorageClear) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "storage", &failure)) return failure;
        if (!StorageOf(ext).empty()) {
            StorageOf(ext).clear();
            Persist(ext);
        }
        return JS_UNDEFINED;
    }

    // Ampify.cache: the host's files, nothing held in the extension. A host without them keeps nothing.
    static CacheHost* Cache(JSContext* ctx, ScriptExtension*& ext, JSValue* failure) {
        ext = Owner(ctx);
        if (!Require(ctx, ext, "storage", failure)) return nullptr;
        return HostOf(ext).Capability<CacheHost>();
    }

    AMPIFY_NATIVE(CacheGet) {
        ScriptExtension* ext = nullptr;
        JSValue failure = JS_UNDEFINED;
        CacheHost* cache = Cache(ctx, ext, &failure);
        if (!cache) return failure;
        std::optional<std::string> raw = cache->ReadCache(ext->id(), String(ctx, argc, argv, 0).value_or(""));
        if (!raw || !Json::Parse(*raw)) return JS_UNDEFINED;  // a file cut short reads as missing
        return JS_NewStringLen(ctx, raw->data(), raw->size());
    }

    AMPIFY_NATIVE(CacheSet) {
        ScriptExtension* ext = nullptr;
        JSValue failure = JS_FALSE;
        CacheHost* cache = Cache(ctx, ext, &failure);
        if (!cache) return failure;
        std::string key = String(ctx, argc, argv, 0).value_or("");
        std::string raw = String(ctx, argc, argv, 1).value_or("");
        if (key.empty() || key.size() > 256) return Throw(ctx, "TypeError", "invalid cache key");
        if (raw.size() > kCacheValueMaxBytes) {
            return Throw(ctx, "QuotaExceeded", "cache value too large: " + std::to_string(kCacheValueMaxBytes) +
                                                   " bytes at most");
        }
        return cache->WriteCache(ext->id(), key, raw) ? JS_TRUE : JS_FALSE;
    }

    AMPIFY_NATIVE(CacheRemove) {
        ScriptExtension* ext = nullptr;
        JSValue failure = JS_UNDEFINED;
        CacheHost* cache = Cache(ctx, ext, &failure);
        if (!cache) return failure;
        cache->RemoveCache(ext->id(), String(ctx, argc, argv, 0).value_or(""));
        return JS_UNDEFINED;
    }
};

}  // namespace

void DefineStorage(api::NativeScope& scope) {
    scope.Function("storageGet", StorageNatives::StorageGet, 1);
    scope.Function("storageSet", StorageNatives::StorageSet, 2);
    scope.Function("storageRemove", StorageNatives::StorageRemove, 1);
    scope.Function("storageClear", StorageNatives::StorageClear, 0);
    scope.Function("cacheGet", StorageNatives::CacheGet, 1);
    scope.Function("cacheSet", StorageNatives::CacheSet, 2);
    scope.Function("cacheRemove", StorageNatives::CacheRemove, 1);
}

// Loads the element's values before main.js runs.
void StartStorage(ScriptExtension& extension) {
    ScriptBridge::StorageOf(&extension) = ParseStorage(ScriptBridge::HostOf(&extension).ReadStorage(extension.id()));
}

void StopStorage(ScriptExtension& extension) { StorageNatives::PersistUnsaved(&extension); }

}  // namespace ampify::natives
