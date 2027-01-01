// Natives of the module playlists (src/core/prelude/playlists.cpp). Permissions: library.read to read them, library.write
// to make one and to change those the element made (src/core/library/playlist_writer.*). Each answer comes back as
// dispatch.http, for the file and the engine are asked off the JavaScript thread.

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/json.hpp"
#include "../base/text_util.hpp"
#include "../library/album_tracks.hpp"
#include "../library/playlist_writer.hpp"
#include "../player/apple_web.hpp"
#include "http.hpp"
#include "library.hpp"

namespace ampify::natives {

namespace {

constexpr std::size_t kMaxCoverBytes = 4 << 20;
constexpr char kNotHere[] = "playlists are not read by this host";

bool IsJpegOrPng(std::string_view bytes) { return bytes.starts_with("\xFF\xD8\xFF") || bytes.starts_with("\x89PNG\r\n"); }

std::string ListJson(const std::vector<LibraryPlaylist>& playlists, const std::function<bool(uint64_t)>& made) {
    Json::Array list;
    for (const LibraryPlaylist& playlist : playlists) {
        list.emplace_back(Json::Object{{"id", Json(PersistentIdText(playlist.persistentId))},
                                       {"name", Json(playlist.name)},
                                       {"count", Json(static_cast<double>(playlist.entries.size()))},
                                       {"mine", Json(made(playlist.persistentId))}});
    }
    return Json(std::move(list)).Dump();
}

std::string TracksJson(const LibraryPlaylist& playlist, const std::vector<LibraryTrack>& tracks) {
    std::map<uint64_t, const LibraryTrack*> byId;
    for (const LibraryTrack& track : tracks) byId.emplace(track.persistentId, &track);
    Json::Array list;
    for (const PlaylistEntry& entry : playlist.entries) {
        const auto found = byId.find(entry.trackId);
        static const LibraryTrack kUnknown;
        const LibraryTrack& track = found == byId.end() ? kUnknown : *found->second;
        list.emplace_back(Json::Object{{"entry", Json(PlaylistEntryText(entry))},
                                       {"persistentId", Json(PersistentIdText(entry.trackId))},
                                       {"catalogId", Json(track.catalogId ? std::to_string(track.catalogId) : "")},
                                       {"title", Json(track.title)},
                                       {"artist", Json(track.artist)},
                                       {"album", Json(track.album)},
                                       {"durationMs", Json(static_cast<double>(track.durationMs))}});
    }
    return Json(std::move(list)).Dump();
}

// The texts of a JSON array, nothing when it holds anything else.
std::optional<std::vector<std::string>> Texts(const std::string& json) {
    const std::optional<Json> given = Json::Parse(json);
    if (!given || !given->AsArray()) return std::nullopt;
    std::vector<std::string> texts;
    for (const Json& item : *given->AsArray()) {
        if (!item.AsString()) return std::nullopt;
        texts.push_back(*item.AsString());
    }
    return texts;
}

std::optional<std::vector<PlaylistEntry>> Entries(const std::string& json) {
    const std::optional<std::vector<std::string>> texts = Texts(json);
    if (!texts || texts->empty() || texts->size() > kMaxSongsPerCall) return std::nullopt;
    std::vector<PlaylistEntry> entries;
    for (const std::string& text : *texts) {
        const std::optional<PlaylistEntry> entry = ParsePlaylistEntry(text);
        if (!entry) return std::nullopt;
        entries.push_back(*entry);
    }
    return entries;
}

struct PlaylistNatives : ScriptBridge {
    // Who made a playlist: an app and an extension may share an id.
    static std::string MakerOf(ScriptExtension* ext) { return ext->manifest().Ref().HostId(); }

    static std::filesystem::path LibraryFileOf(ScriptExtension* ext) {
        LibraryHost* library = HostOf(ext).Capability<LibraryHost>();
        return library ? library->LibraryFile() : std::filesystem::path();
    }

    // native.playlistsList(): [{id, name, count, mine}].
    AMPIFY_NATIVE(List) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.read", &failure)) return failure;
        PlaylistHost* host = HostOf(ext).Capability<PlaylistHost>();
        return RequestStarted(ctx, SubmitHttp(ext, [host, file = LibraryFileOf(ext), id = MakerOf(ext)]() -> HttpResponse {
            if (file.empty()) return {0, kNotHere};
            const MusicDbResult library = ReadMusicDb(file);
            if (!library.error.empty()) return {0, library.error};
            if (!library.playlistsError.empty()) return {0, library.playlistsError};
            return {200, ListJson(library.playlists, [&](uint64_t playlist) {
                return host && PlaylistWriter(*host, file, id).Made(playlist);
            })};
        }));
    }

    // native.playlistTracks(id): [{entry, persistentId, catalogId, title, artist, album, durationMs}], null without it.
    AMPIFY_NATIVE(Tracks) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.read", &failure)) return failure;
        const uint64_t wanted = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        return RequestStarted(ctx, SubmitHttp(ext, [file = LibraryFileOf(ext), wanted]() -> HttpResponse {
            if (file.empty()) return {0, kNotHere};
            const MusicDbResult library = ReadMusicDb(file);
            if (!library.error.empty()) return {0, library.error};
            if (!library.playlistsError.empty()) return {0, library.playlistsError};
            const auto found = std::ranges::find(library.playlists, wanted, &LibraryPlaylist::persistentId);
            return {200, found == library.playlists.end() ? "null" : TracksJson(*found, library.tracks)};
        }));
    }

    // Runs `change` with the element's writer, off the JavaScript thread.
    static JSValue Write(JSContext* ctx, ScriptExtension* ext, std::function<HttpResponse(PlaylistWriter&)> change) {
        PlaylistHost* host = HostOf(ext).Capability<PlaylistHost>();
        return RequestStarted(ctx, SubmitHttp(ext, [host, file = LibraryFileOf(ext), id = MakerOf(ext), stopped = StoppedSinceNow(ext),
                                                    change = std::move(change)]() -> HttpResponse {
            if (!host) return {0, "playlists are only changed from Apple Music's window"};
            PlaylistWriter writer(*host, file, id, stopped);
            return change(writer);
        }));
    }

    // The name and description of a JSON object; throws through `failure` what Apple would refuse.
    static std::optional<PlaylistDetails> Details(JSContext* ctx, const std::string& json, JSValue* failure) {
        const std::optional<Json> given = Json::Parse(json);
        PlaylistDetails details;
        for (const auto& [name, target, most] :
             {std::tuple{"name", &details.name, kMaxPlaylistName}, {"description", &details.description, kMaxPlaylistDescription}}) {
            const Json* value = given ? given->Find(name) : nullptr;
            if (!value || !value->AsString()) continue;
            *target = std::string(TrimSpace(*value->AsString()));
            if (CodePointCount(**target) <= most) continue;
            *failure = Throw(ctx, "RangeError",
                             std::string("playlists: the ") + name + " is over " + std::to_string(most) + " characters");
            return std::nullopt;
        }
        if (details.name && details.name->empty()) {
            *failure = Throw(ctx, "TypeError", "playlists: a playlist needs a name");
            return std::nullopt;
        }
        return details;
    }

    // native.playlistCreate(detailsJson, cover): cover is the https address of a picture, under the rules of an image.
    AMPIFY_NATIVE(Create) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.write", &failure)) return failure;
        std::optional<PlaylistDetails> details = Details(ctx, String(ctx, argc, argv, 0).value_or(""), &failure);
        if (!details) return failure;
        if (!details->name) return Throw(ctx, "TypeError", "playlists: a playlist needs a name");
        const std::string cover = String(ctx, argc, argv, 1).value_or("");
        const std::string site = HttpsHost(cover);
        const std::vector<std::string> hosts = ext->manifest().NetworkHosts();
        const bool declared = !site.empty() && std::ranges::find(hosts, site) != hosts.end();
        if (!IsArtworkAddress(cover) && !declared) {
            return Throw(ctx, "PermissionDenied",
                         "playlists.create: the cover must be an https picture of Apple's or of a host of manifest.json");
        }
        Host* host = &HostOf(ext);
        return Write(ctx, ext, [host, cover, details = *std::move(details)](PlaylistWriter& writer) mutable -> HttpResponse {
            HttpResponse picture = host->HttpGet(cover);
            if (picture.status != 200) return {kCoverRefused, "the cover did not load (status " + std::to_string(picture.status) + ")"};
            if (!IsJpegOrPng(picture.text)) return {kCoverRefused, "the cover is neither a JPEG nor a PNG"};
            if (picture.text.size() > kMaxCoverBytes) return {kCoverRefused, "the cover is over 4 MB"};
            details.cover = std::move(picture.text);
            return writer.Create(details);
        });
    }

    // native.playlistEdit(id, detailsJson)
    AMPIFY_NATIVE(Edit) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.write", &failure)) return failure;
        const uint64_t playlist = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        std::optional<PlaylistDetails> details = Details(ctx, String(ctx, argc, argv, 1).value_or(""), &failure);
        if (!details) return failure;
        if (!details->name && !details->description) {
            return Throw(ctx, "TypeError", "playlists.edit expects a name or a description");
        }
        return Write(ctx, ext, [playlist, details = *std::move(details)](PlaylistWriter& writer) {
            return writer.Edit(playlist, details);
        });
    }

    // The entry of argument `index`; nothing for "", and throws through `failure` for anything else.
    static std::optional<PlaylistEntry> Before(JSContext* ctx, const std::string& text, JSValue* failure) {
        std::optional<PlaylistEntry> entry = ParsePlaylistEntry(text);
        if (!entry && !text.empty()) *failure = Throw(ctx, "TypeError", "playlists: before expects an entry of playlists.tracks");
        return entry;
    }

    // native.playlistAdd(id, catalogIdsJson, before)
    AMPIFY_NATIVE(Add) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.write", &failure)) return failure;
        const uint64_t playlist = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        std::optional<std::vector<std::string>> songs = Texts(String(ctx, argc, argv, 1).value_or(""));
        if (!songs || songs->empty() || songs->size() > kMaxSongsPerCall ||
            std::ranges::any_of(*songs, [](const std::string& id) { return appleweb::CatalogIds({id}).empty(); })) {
            return Throw(ctx, "TypeError", "playlists.add expects 1 to 1000 catalog ids (digits only)");
        }
        const std::optional<PlaylistEntry> before = Before(ctx, String(ctx, argc, argv, 2).value_or(""), &failure);
        if (!JS_IsUndefined(failure)) return failure;
        return Write(ctx, ext, [playlist, songs = *std::move(songs), before](PlaylistWriter& writer) {
            return writer.Add(playlist, songs, before);
        });
    }

    // native.playlistMove(id, entriesJson, before)
    AMPIFY_NATIVE(Move) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.write", &failure)) return failure;
        const uint64_t playlist = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        std::optional<std::vector<PlaylistEntry>> entries = Entries(String(ctx, argc, argv, 1).value_or(""));
        const std::optional<PlaylistEntry> before = ParsePlaylistEntry(String(ctx, argc, argv, 2).value_or(""));
        if (!entries || !before) {
            return Throw(ctx, "TypeError", "playlists.move expects entries of playlists.tracks, and the one they go before");
        }
        return Write(ctx, ext, [playlist, entries = *std::move(entries), before = *before](PlaylistWriter& writer) {
            return writer.Move(playlist, entries, before);
        });
    }

    // native.playlistRemove(id, entriesJson)
    AMPIFY_NATIVE(Remove) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.write", &failure)) return failure;
        const uint64_t playlist = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        std::optional<std::vector<PlaylistEntry>> entries = Entries(String(ctx, argc, argv, 1).value_or(""));
        if (!entries) return Throw(ctx, "TypeError", "playlists.remove expects 1 to 1000 entries of playlists.tracks");
        return Write(ctx, ext, [playlist, entries = *std::move(entries)](PlaylistWriter& writer) {
            return writer.Remove(playlist, entries);
        });
    }

    // native.playlistOpen(id): its page in Apple Music's main window.
    AMPIFY_NATIVE(Open) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "library.read", &failure)) return failure;
        const uint64_t playlist = ParsePersistentId(String(ctx, argc, argv, 0).value_or(""));
        if (!playlist) return Throw(ctx, "TypeError", "playlists.open expects the id of a playlist");
        HostOf(ext).Ui().RequestPlaylistPage(playlist);
        return JS_UNDEFINED;
    }
};

}  // namespace

void DefinePlaylists(api::NativeScope& scope) {
    scope.Function("playlistsList", PlaylistNatives::List, 0);
    scope.Function("playlistTracks", PlaylistNatives::Tracks, 1);
    scope.Function("playlistCreate", PlaylistNatives::Create, 2);
    scope.Function("playlistEdit", PlaylistNatives::Edit, 2);
    scope.Function("playlistAdd", PlaylistNatives::Add, 3);
    scope.Function("playlistMove", PlaylistNatives::Move, 3);
    scope.Function("playlistRemove", PlaylistNatives::Remove, 2);
    scope.Function("playlistOpen", PlaylistNatives::Open, 1);
}

}  // namespace ampify::natives
