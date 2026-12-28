#include "song_twin.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "catalog_reading.hpp"

namespace ampify::appleweb {

namespace {

constexpr double kSameLengthMs = 6000;  // a clean version cuts or fades a little
constexpr std::size_t kMostAlbums = 5;
constexpr int kHttpOk = 200;

std::string Joined(const std::vector<std::string>& ids) {
    std::string text;
    for (const std::string& id : ids) text += (text.empty() ? "" : ",") + id;
    return text;
}

const CatalogSong* FirstTwin(const std::vector<CatalogSong>& songs, const CatalogSong& song, std::string_view rating) {
    const auto found = std::find_if(songs.begin(), songs.end(),
                                    [&](const CatalogSong& other) { return IsTwin(song, other, rating); });
    return found == songs.end() ? nullptr : &*found;
}

std::vector<CatalogSong> SongsOf(const Json* data) {
    std::vector<CatalogSong> songs;
    for (const Json& entry : ListOf(data)) {
        if (std::optional<CatalogSong> song = ReadCatalogSong(entry)) songs.push_back(*std::move(song));
    }
    return songs;
}

std::optional<CatalogSong> OnTwinAlbum(Asked& apple, const std::string& albumId, const CatalogSong& song,
                                       std::string_view rating) {
    const Json album = apple.Get("/albums/" + albumId + "?views=other-versions");
    const Json::Array& found = ListOf(album.Find("data"));
    const std::vector<std::string> ids = found.empty() ? std::vector<std::string>{} : TwinAlbums(found.front(), rating);
    if (ids.empty()) return std::nullopt;
    const Json albums = apple.Get("/albums?ids=" + Joined(ids) + "&include=tracks");
    for (const std::string& id : ids) {  // Apple may answer in another order
        for (const Json& other : ListOf(albums.Find("data"))) {
            if (TextOf(&other, "id") != id) continue;
            const std::vector<CatalogSong> songs = SongsOf(Path(&other, {"relationships", "tracks", "data"}));
            if (const CatalogSong* twin = FirstTwin(songs, song, rating)) return *twin;
        }
    }
    return std::nullopt;
}

std::optional<CatalogSong> BySearch(Asked& apple, const CatalogSong& song, std::string_view rating) {
    const Json results = apple.Get("/search?types=songs&limit=25&term=" + Escaped(song.title + " " + song.artist));
    std::vector<CatalogSong> songs = SongsOf(Path(&results, {"results", "songs", "data"}));
    std::erase_if(songs, [&](const CatalogSong& other) { return Plain(other.artist) != Plain(song.artist); });
    const CatalogSong* twin = FirstTwin(songs, song, rating);
    return twin ? std::optional(*twin) : std::nullopt;
}

HttpResponse Answer(const std::optional<CatalogSong>& twin) {
    Json value;
    if (twin) {
        value = Json(Json::Object{{"id", Json(twin->id)}, {"title", Json(twin->title)}, {"artist", Json(twin->artist)},
                                  {"album", Json(twin->album)}, {"rating", Json(twin->rating)}});
    }
    return {kHttpOk, Json(Json::Object{{"twin", std::move(value)}}).Dump()};
}

}  // namespace

std::optional<CatalogSong> ReadCatalogSong(const Json& resource) {
    const Json* attributes = resource.Find("attributes");
    if (!attributes || TextOf(&resource, "type") != "songs") return std::nullopt;
    return CatalogSong{TextOf(&resource, "id"), TextOf(attributes, "name"), TextOf(attributes, "artistName"),
                       TextOf(attributes, "albumName"), TextOf(attributes, "contentRating"),
                       NumberOf(attributes, "durationInMillis")};
}

bool IsTwin(const CatalogSong& song, const CatalogSong& candidate, std::string_view rating) {
    return candidate.rating == rating && Plain(candidate.title) == Plain(song.title) &&
           std::abs(candidate.durationMs - song.durationMs) <= kSameLengthMs;
}

std::vector<std::string> TwinAlbums(const Json& album, std::string_view rating) {
    struct Version {
        bool renamed = false;
        double apart = 0;  // in number of songs
        std::string id;
    };
    const Json* own = album.Find("attributes");
    std::vector<Version> versions;
    for (const Json& other : ListOf(Path(&album, {"views", "other-versions", "data"}))) {
        const Json* attributes = other.Find("attributes");
        if (TextOf(attributes, "contentRating") != rating || CatalogIds({TextOf(&other, "id")}).empty()) continue;
        versions.push_back({TextOf(attributes, "name") != TextOf(own, "name"),
                            std::abs(NumberOf(attributes, "trackCount") - NumberOf(own, "trackCount")),
                            TextOf(&other, "id")});
    }
    std::stable_sort(versions.begin(), versions.end(), [](const Version& a, const Version& b) {
        return std::tie(a.renamed, a.apart) < std::tie(b.renamed, b.apart);
    });
    std::vector<std::string> ids;
    for (const Version& version : versions) {
        if (ids.size() < kMostAlbums) ids.push_back(version.id);
    }
    return ids;
}

HttpResponse Twin(const Fetch& fetch, const std::string& storefront, const std::string& id, const std::string& rating) {
    Asked apple(fetch, storefront);
    const Json answer = apple.Get("/songs/" + id + "?include=albums");
    const std::vector<CatalogSong> songs = SongsOf(answer.Find("data"));
    const std::string opposite = rating == "clean" ? "explicit" : "clean";
    std::optional<CatalogSong> twin;
    if (!songs.empty() && songs.front().rating == opposite) {
        const Json& song = ListOf(answer.Find("data")).front();
        const Json::Array& albums = ListOf(Path(&song, {"relationships", "albums", "data"}));
        const std::string album = albums.empty() ? "" : TextOf(&albums.front(), "id");
        if (!CatalogIds({album}).empty()) twin = OnTwinAlbum(apple, album, songs.front(), rating);
        if (!twin) twin = BySearch(apple, songs.front(), rating);
    }
    if (!apple.failure().empty()) return {0, apple.failure()};
    return Answer(twin);
}

}  // namespace ampify::appleweb
