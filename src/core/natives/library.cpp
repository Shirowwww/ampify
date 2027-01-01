// Natives of the module library (src/core/prelude/library.cpp). Permission: library.read. The library file is read
// off the JavaScript thread (src/core/library/musicdb.*), and its answer is kept for every element of the process
// until the file's date or size changes, since Apple Music rewrites it after each play. The tracks go to JavaScript in
// parts: 100,000 of them are 40 MB of text, too much to hold and to parse at once.

#include "library.hpp"

#include <algorithm>
#include <mutex>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/json.hpp"
#include "../base/text_util.hpp"
#include "../library/album_tracks.hpp"
#include "../library/musicdb.hpp"

namespace ampify {

bool IsLibraryArtwork(Host& host, const std::string& address) {
    LibraryHost* library = host.Capability<LibraryHost>();
    if (!library || address.empty()) return false;
    return Utf8ToPath(address).parent_path() == library->LibraryFile().parent_path() / "artwork";
}

}  // namespace ampify

namespace ampify::natives {

namespace {

constexpr size_t kTracksPerPart = 2000;

struct LibraryCache {
    std::mutex readMutex;  // held while the file is read, so two elements do not read it twice
    std::mutex mutex;      // held while the fields below are used: the JavaScript thread never waits for a read
    std::filesystem::path file;
    std::filesystem::file_time_type modified;
    uintmax_t size = 0;
    std::vector<std::string> parts;  // JSON arrays of kTracksPerPart tracks
    uint32_t reading = 0;            // grows with each read of the file; 0 until one succeeds
};

LibraryCache& Cache() {
    static LibraryCache cache;
    return cache;
}

std::string TracksJson(std::span<const LibraryTrack> tracks) {
    Json::Array list;
    list.reserve(tracks.size());
    for (const LibraryTrack& t : tracks) {
        list.emplace_back(Json::Object{{"persistentId", Json(PersistentIdText(t.persistentId))},
                                       {"catalogId", Json(t.catalogId ? std::to_string(t.catalogId) : std::string())},
                                       {"title", Json(t.title)},
                                       {"artist", Json(t.artist)},
                                       {"album", Json(t.album)},
                                       {"albumArtist", Json(t.albumArtist)},
                                       {"genre", Json(t.genre)},
                                       {"composer", Json(t.composer)},
                                       {"year", Json(static_cast<double>(t.year))},
                                       {"trackNumber", Json(static_cast<double>(t.trackNumber))},
                                       {"discNumber", Json(static_cast<double>(t.discNumber))},
                                       {"albumId", Json(t.albumId ? PersistentIdText(t.albumId) : std::string())},
                                       {"playCount", Json(static_cast<double>(t.playCount))},
                                       {"skipCount", Json(static_cast<double>(t.skipCount))},
                                       {"lastPlayed", Json(static_cast<double>(t.lastPlayedMs))},
                                       {"dateAdded", Json(static_cast<double>(t.dateAddedMs))},
                                       {"durationMs", Json(static_cast<double>(t.durationMs))}});
    }
    return Json(std::move(list)).Dump();
}

std::vector<std::string> PartsOf(std::span<const LibraryTrack> tracks) {
    std::vector<std::string> parts;
    for (size_t at = 0; at < tracks.size(); at += kTracksPerPart) {
        parts.push_back(TracksJson(tracks.subspan(at, std::min(kTracksPerPart, tracks.size() - at))));
    }
    return parts;
}

HttpResponse ReadingAnswer(const LibraryCache& cache) {
    return {200, Json(Json::Object{{"reading", Json(static_cast<double>(cache.reading))},
                                   {"parts", Json(static_cast<double>(cache.parts.size()))}}).Dump()};
}

// Worker thread: status 200 and {"reading","parts"}, or 0 and why.
HttpResponse ReadTracks(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::file_time_type modified = std::filesystem::last_write_time(file, ec);
    uintmax_t size = ec ? 0 : std::filesystem::file_size(file, ec);
    if (ec) return {0, "no Apple Music library was found"};
    LibraryCache& cache = Cache();
    std::lock_guard<std::mutex> readLock(cache.readMutex);
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (cache.reading && cache.file == file && cache.modified == modified && cache.size == size) {
            return ReadingAnswer(cache);
        }
    }
    MusicDbResult result = ReadMusicDb(file);
    if (!result.error.empty()) return {0, result.error};
    std::vector<std::string> parts = PartsOf(result.tracks);
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.file = file;
    cache.modified = modified;
    cache.size = size;
    cache.parts = std::move(parts);
    cache.reading++;
    return ReadingAnswer(cache);
}

struct LibraryNatives : ScriptBridge {
    // native.libraryTracks(): starts reading the library and returns the request's id. The answer comes back as
    // dispatch.http.
    AMPIFY_NATIVE(Tracks) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.read", &failure)) return failure;
        LibraryHost* library = HostOf(ext).Capability<LibraryHost>();
        std::filesystem::path file = library ? library->LibraryFile() : std::filesystem::path();
        uint32_t id = SubmitHttp(ext, [file]() -> HttpResponse {
            if (file.empty()) return {0, "the library is not read by this host"};
            return ReadTracks(file);
        });
        return RequestStarted(ctx, id);
    }

    // native.libraryPart(reading, index): the tracks of that part as JSON text, or undefined once the library was read
    // again since `reading`.
    AMPIFY_NATIVE(Part) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.read", &failure)) return failure;
        const double reading = Number(ctx, argc, argv, 0);
        const double index = Number(ctx, argc, argv, 1);
        LibraryCache& cache = Cache();
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (reading != cache.reading || !(index >= 0 && index < static_cast<double>(cache.parts.size()))) return JS_UNDEFINED;
        const std::string& part = cache.parts[static_cast<size_t>(index)];
        return JS_NewStringLen(ctx, part.data(), part.size());
    }

    // native.libraryArtwork(persistentId): starts looking for the song's picture and returns the request's id. The
    // answer comes back as dispatch.http: status 200 and its path, "" without one. An id comes from the queue
    // (player.read) or from the tracks (library.read): either permission will do.
    AMPIFY_NATIVE(Artwork) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!ext->manifest().HasPermission("player.read") && !Require(ctx, ext, "library.read", &failure)) return failure;
        const uint64_t song = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        if (song == 0) return Throw(ctx, "TypeError", "library.artwork expects a song's persistentId");
        LibraryHost* library = HostOf(ext).Capability<LibraryHost>();
        return RequestStarted(ctx, SubmitHttp(ext, [library, song]() -> HttpResponse {
            return {200, library ? PathToUtf8(library->ArtworkFile(song)) : std::string()};
        }));
    }
};

}  // namespace

void DefineLibrary(api::NativeScope& scope) {
    scope.Function("libraryTracks", LibraryNatives::Tracks, 0);
    scope.Function("libraryPart", LibraryNatives::Part, 2);
    scope.Function("libraryArtwork", LibraryNatives::Artwork, 1);
}

}  // namespace ampify::natives
