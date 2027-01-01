#include "catalog_songs.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <utility>

#include "../base/json.hpp"
#include "catalog_reading.hpp"

namespace ampify::appleweb {

namespace {

constexpr int kHttpOk = 200;
constexpr int kHttpNotFound = 404;
constexpr std::size_t kIsrcLength = 12;
constexpr char kSongFields[] =
    "&fields%5Bsongs%5D=name,artistName,albumName,isrc,durationInMillis,contentRating,releaseDate,playParams,artwork,url";
constexpr char kAlbumFields[] = "&fields%5Balbums%5D=name,artistName,isSingle,isCompilation,releaseDate";

bool IsTrue(const Json* object, std::string_view name) {
    const Json* value = object ? object->Find(name) : nullptr;
    return value && value->AsBool() && *value->AsBool();
}

// `album`: the attributes of the album the song comes from, null when Apple did not say.
Json SongJson(const Json& song, const Json* album, const std::string& upc) {
    const Json* attributes = song.Find("attributes");
    Json::Object shown{{"id", Json(TextOf(&song, "id"))},
                       {"isrc", Json(TextOf(attributes, "isrc"))},
                       {"title", Json(TextOf(attributes, "name"))},
                       {"artist", Json(TextOf(attributes, "artistName"))},
                       {"album", Json(TextOf(attributes, "albumName"))},
                       {"durationMs", Json(NumberOf(attributes, "durationInMillis"))},
                       {"rating", Json(TextOf(attributes, "contentRating"))},
                       {"date", Json(TextOf(attributes, "releaseDate"))},
                       {"playable", Json(Path(attributes, {"playParams"}) != nullptr)},
                       {"artwork", Json(TextOf(Path(attributes, {"artwork"}), "url"))},
                       {"url", Json(TextOf(attributes, "url"))},
                       {"albumArtist", Json(TextOf(album, "artistName"))},
                       {"albumDate", Json(TextOf(album, "releaseDate"))},
                       {"compilation", Json(IsTrue(album, "isCompilation"))},
                       {"single", Json(IsTrue(album, "isSingle"))}};
    if (!upc.empty()) shown.emplace_back("upc", Json(upc));
    return Json(std::move(shown));
}

Json::Array SongsIn(const Json::Array& songs) {
    Json::Array shown;
    for (const Json& song : songs) {
        const Json::Array& albums = ListOf(Path(&song, {"relationships", "albums", "data"}));
        shown.push_back(SongJson(song, albums.empty() ? nullptr : albums.front().Find("attributes"), {}));
    }
    return shown;
}

// The songs of the albums of an answer, each with the code its album was asked by.
Json::Array SongsOfAlbums(const Json& answer) {
    std::map<std::string, const Json*> albums;
    for (const Json& album : ListOf(answer.Find("data"))) albums.emplace(TextOf(&album, "id"), &album);
    Json::Array shown;
    const Json* codes = Path(&answer, {"meta", "filters", "upc"});
    if (!codes || !codes->AsObject()) return shown;
    for (const auto& [code, named] : *codes->AsObject()) {
        for (const Json& reference : ListOf(&named)) {
            const auto album = albums.find(TextOf(&reference, "id"));
            if (album == albums.end()) continue;
            for (const Json& song : ListOf(Path(album->second, {"relationships", "tracks", "data"}))) {
                if (TextOf(&song, "type") == "songs") shown.push_back(SongJson(song, album->second->Find("attributes"), code));
            }
        }
    }
    return shown;
}

std::string Joined(const std::vector<std::string>& codes) {
    std::string text;
    for (const std::string& code : codes) text += (text.empty() ? "" : ",") + code;
    return text;
}

HttpResponse Shown(Json::Array songs) {
    return {kHttpOk, Json(Json::Object{{"songs", Json(std::move(songs))}}).Dump()};
}

}  // namespace

std::optional<SongKey> SongKeyOf(std::string_view name) {
    if (name == "isrc") return SongKey::Isrc;
    if (name == "ids") return SongKey::Id;
    if (name == "upc") return SongKey::Upc;
    return std::nullopt;
}

std::size_t MaxCodes(SongKey key) { return key == SongKey::Id ? 100 : 25; }

bool IsCode(SongKey key, std::string_view code) {
    const auto all = [&](int (*accepts)(int)) {
        return std::ranges::all_of(code, [&](char c) { return accepts(static_cast<unsigned char>(c)) != 0; });
    };
    switch (key) {
        case SongKey::Isrc: return code.size() == kIsrcLength && all(std::isalnum);
        case SongKey::Id: return !code.empty() && code.size() <= 20 && all(std::isdigit);
        case SongKey::Upc: return code.size() >= 8 && code.size() <= 14 && all(std::isdigit);
    }
    return false;
}

HttpResponse Songs(const Fetch& fetch, const std::string& storefront, SongKey key, const std::vector<std::string>& codes) {
    if (codes.empty()) return Shown({});
    std::string path = storefront;
    if (key == SongKey::Upc) path += "/albums?filter%5Bupc%5D=" + Joined(codes) + "&include=tracks";
    else path += (key == SongKey::Isrc ? "/songs?filter%5Bisrc%5D=" : "/songs?ids=") + Joined(codes) + "&include%5Bsongs%5D=albums";
    const HttpResponse answer = CatalogAsk(fetch, path + kSongFields + kAlbumFields);
    if (answer.status == kHttpNotFound) return Shown({});
    if (answer.status == 0) return answer;
    const std::optional<Json> json = answer.status == kHttpOk ? Json::Parse(answer.text) : std::nullopt;
    if (!json) return {0, "Apple's catalog answered " + std::to_string(answer.status)};
    return Shown(key == SongKey::Upc ? SongsOfAlbums(*json) : SongsIn(ListOf(json->Find("data"))));
}

HttpResponse SearchSongs(const Fetch& fetch, const std::string& storefront, const std::string& text) {
    if (const int64_t wait = TakeSearchTurn(); wait > 0) return {kTooManyRequests, std::to_string(wait)};
    const HttpResponse answer = CatalogAsk(fetch, storefront + "/search?types=songs&limit=25&term=" + Escaped(text) +
                                                      "&include%5Bsongs%5D=albums" + kSongFields + kAlbumFields);
    if (answer.status == kTooManyRequests) return {kTooManyRequests, std::to_string(SearchPauseMs())};
    if (answer.status == 0) return answer;
    const std::optional<Json> json = answer.status == kHttpOk ? Json::Parse(answer.text) : std::nullopt;
    if (!json) return {0, "Apple's catalog answered " + std::to_string(answer.status)};
    return Shown(SongsIn(ListOf(Path(&*json, {"results", "songs", "data"}))));
}

}  // namespace ampify::appleweb
