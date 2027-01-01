// Natives of the module music (src/core/prelude/music.cpp). Permission player.read: the script learns about songs,
// as the player tells it about the one playing; the beat also listens to the sound with audio.analyze.
// The kernel talks to Apple's public web API itself (src/core/player/apple_web.*),
// so the element needs no network permission and never sees the token.

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../player/apple_web.hpp"
#include "../player/beat_reading.hpp"
#include "../player/catalog_find.hpp"
#include "../player/catalog_songs.hpp"
#include "../player/song_twin.hpp"
#include "http.hpp"

namespace ampify::natives {

namespace {

constexpr std::size_t kMaxSearchBytes = 500;  // no name is this long: a longer one is a damaged tag

std::vector<std::string> SplitIds(const std::string& text) {
    std::vector<std::string> ids;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t comma = text.find(',', start);
        if (comma == std::string::npos) comma = text.size();
        if (comma > start) ids.push_back(text.substr(start, comma - start));
        start = comma + 1;
    }
    return ids;
}

}  // namespace

struct MusicNatives : ScriptBridge {
    // Submits what `ask` asks Apple through the host's own requests.
    static uint32_t SubmitToApple(ScriptExtension* ext, Host& host,
                                  std::function<HttpResponse(const appleweb::Fetch&)> ask) {
        HttpPostHost* sender = host.Capability<HttpPostHost>();
        return SubmitHttp(ext, [host = &host, sender, ask = std::move(ask)]() -> HttpResponse {
            if (!sender) return {0, "this host cannot reach Apple's web API"};
            return ask(appleweb::Fetch{
                [host](const std::string& url) { return host->HttpGet(url); },
                [sender](const std::string& url, const HttpHeaders& headers) {
                    return sender->HttpGetWithHeaders(url, headers);
                }});
        });
    }

    // native.musicAnalysis(idsCommaSeparated, storefront): a request whose answer is {"items":{...}}.
    AMPIFY_NATIVE(MusicAnalysis) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        std::vector<std::string> ids = appleweb::CatalogIds(SplitIds(String(ctx, argc, argv, 0).value_or("")));
        std::string storefront = appleweb::Storefront(String(ctx, argc, argv, 1).value_or(""));
        uint32_t id = SubmitToApple(ext, HostOf(ext), [ids, storefront](const appleweb::Fetch& fetch) -> HttpResponse {
            if (ids.empty()) return {200, "{\"items\":{}}"};
            return appleweb::Analysis(fetch, storefront, ids);
        });
        return RequestStarted(ctx, id);
    }

    // native.musicTwin(id, rating, storefront): a request whose answer is {"twin":{...}} or {"twin":null}.
    AMPIFY_NATIVE(MusicTwin) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        const std::vector<std::string> ids = appleweb::CatalogIds({String(ctx, argc, argv, 0).value_or("")});
        const std::string rating = String(ctx, argc, argv, 1).value_or("") == "clean" ? "clean" : "explicit";
        const std::string storefront = appleweb::Storefront(String(ctx, argc, argv, 2).value_or(""));
        uint32_t id = SubmitToApple(ext, HostOf(ext), [=](const appleweb::Fetch& fetch) -> HttpResponse {
            if (ids.empty()) return {200, "{\"twin\":null}"};
            return appleweb::Twin(fetch, storefront, ids.front(), rating);
        });
        return RequestStarted(ctx, id);
    }

    // native.musicFind(kind, name, artist, storefront): a request whose answer is {"found":{...}} or {"found":null}.
    AMPIFY_NATIVE(MusicFind) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        const appleweb::Wanted wanted{String(ctx, argc, argv, 0).value_or(""), String(ctx, argc, argv, 1).value_or(""),
                                      String(ctx, argc, argv, 2).value_or("")};
        if (wanted.kind != "artist" && wanted.kind != "album" && wanted.kind != "song") {
            return Throw(ctx, "TypeError", "music.find: kind expects artist, album or song");
        }
        const std::string storefront = appleweb::Storefront(String(ctx, argc, argv, 3).value_or(""));
        uint32_t id = SubmitToApple(ext, HostOf(ext), [=](const appleweb::Fetch& fetch) -> HttpResponse {
            if (wanted.name.empty() || wanted.name.size() + wanted.artist.size() > kMaxSearchBytes) return {200, "{\"found\":null}"};
            return appleweb::Find(fetch, storefront, wanted);
        });
        return RequestStarted(ctx, id);
    }

    // native.musicSongs(key, codesCommaSeparated, storefront): a request whose answer is {"songs":[...]}.
    AMPIFY_NATIVE(MusicSongs) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        const std::optional<appleweb::SongKey> key = appleweb::SongKeyOf(String(ctx, argc, argv, 0).value_or(""));
        if (!key) return Throw(ctx, "TypeError", "music.songs expects { isrc }, { ids } or { upc }");
        const std::vector<std::string> codes = SplitIds(String(ctx, argc, argv, 1).value_or(""));
        if (codes.size() > appleweb::MaxCodes(*key)) {
            return Throw(ctx, "RangeError", "music.songs: " + std::to_string(appleweb::MaxCodes(*key)) + " codes at most");
        }
        const auto wrong = std::ranges::find_if(codes, [&](const std::string& code) { return !appleweb::IsCode(*key, code); });
        if (wrong != codes.end()) return Throw(ctx, "TypeError", "music.songs: not such a code: " + *wrong);
        const std::string storefront = appleweb::Storefront(String(ctx, argc, argv, 2).value_or(""));
        return RequestStarted(ctx, SubmitToApple(ext, HostOf(ext), [=](const appleweb::Fetch& fetch) {
            return appleweb::Songs(fetch, storefront, *key, codes);
        }));
    }

    // native.musicSearch(text, storefront): the same answer, or status 429 and the milliseconds to wait.
    AMPIFY_NATIVE(MusicSearch) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        const std::string words = String(ctx, argc, argv, 0).value_or("");
        const std::string storefront = appleweb::Storefront(String(ctx, argc, argv, 1).value_or(""));
        return RequestStarted(ctx, SubmitToApple(ext, HostOf(ext), [=](const appleweb::Fetch& fetch) -> HttpResponse {
            if (words.empty() || words.size() > kMaxSearchBytes) return {200, "{\"songs\":[]}"};
            return appleweb::SearchSongs(fetch, storefront, words);
        }));
    }

    // native.musicBeat(source): the BeatReading as JSON text; "none" in a process that does not follow the player.
    AMPIFY_NATIVE(MusicBeat) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, "player.read", &failure)) return failure;
        BeatHost* host = HostOf(ext).Capability<BeatHost>();
        const BeatWanted wanted = BeatWantedFrom(String(ctx, argc, argv, 0).value_or(""));
        const bool sound = ext->manifest().HasPermission("audio.analyze");
        const BeatReading reading = host ? host->Beat(sound, wanted) : BeatReading{};
        const std::string text = BeatJson(reading).Dump();
        return JS_NewStringLen(ctx, text.data(), text.size());
    }
};

void DefineMusic(api::NativeScope& scope) {
    scope.Function("musicAnalysis", MusicNatives::MusicAnalysis, 2);
    scope.Function("musicTwin", MusicNatives::MusicTwin, 3);
    scope.Function("musicFind", MusicNatives::MusicFind, 4);
    scope.Function("musicSongs", MusicNatives::MusicSongs, 3);
    scope.Function("musicSearch", MusicNatives::MusicSearch, 2);
    scope.Function("musicBeat", MusicNatives::MusicBeat, 1);
}

}  // namespace ampify::natives
