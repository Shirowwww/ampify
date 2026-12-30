// Module storage: Ampify.storage, JSON values kept per element. Natives: src/core/natives/storage.cpp.

namespace ampify::prelude {

extern const char kStorage[];
const char kStorage[] = R"AMPIFYJS(
  // JSON for a value to keep. Half a character, as a title cut in the middle of an emoji leaves, is no valid JSON once
  // written ("\ud83d"): the value would be refused whole, so U+FFFD takes its place.
  const jsonToKeep = (value) => {
    const raw = JSON.stringify(value);
    if (raw === undefined || !raw.includes("\\ud")) return raw;
    return raw.replace(/\\(?:ud[89a-f][0-9a-f]{2}|.)/g, (escape) => (escape.startsWith("\\ud") ? "\ufffd" : escape));
  };
  Ampify.storage = {
    get(key, fallback) {
      const raw = native.storageGet(text(key));
      return raw === undefined ? fallback : JSON.parse(raw);
    },
    set(key, value) {
      const raw = jsonToKeep(value);
      if (raw === undefined) throw new TypeError("storage.set: the value is not JSON");
      native.storageSet(text(key), raw);
    },
    remove(key) {
      native.storageRemove(text(key));
    },
    // Every value of this element, gone.
    clear() {
      native.storageClear();
    },
  };
  // Values kept across runs in their own files, 32 MB per element, the least used dropped first: for what can be
  // fetched again. set() answers false when the value could not be kept.
  Ampify.cache = {
    get(key, fallback) {
      const raw = native.cacheGet(text(key));
      return raw === undefined ? fallback : JSON.parse(raw);
    },
    set(key, value) {
      const raw = jsonToKeep(value);
      if (raw === undefined) throw new TypeError("cache.set: the value is not JSON");
      return native.cacheSet(text(key), raw);
    },
    remove(key) {
      native.cacheRemove(text(key));
    },
  };
)AMPIFYJS";

}  // namespace ampify::prelude
