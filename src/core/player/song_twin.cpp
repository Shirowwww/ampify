#include "song_twin.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <tuple>
#include <utility>

namespace ampify::appleweb {

namespace {

constexpr double kSameLengthMs = 6000;  // a clean version cuts or fades a little
constexpr std::size_t kMostAlbums = 5;
constexpr int kHttpOk = 200;
constexpr int kHttpNotFound = 404;

std::string TextOf(const Json* object, std::string_view name) {
    const Json* value = object ? object->Find(name) : nullptr;
    const std::string* text = value ? value->AsString() : nullptr;
    return text ? *text : std::string();
}

double NumberOf(const Json* object, std::string_view name) {
    const Json* value = object ? object->Find(name) : nullptr;
    const double* number = value ? value->AsNumber() : nullptr;
    return number ? *number : 0;
}

// object.a.b.c, null as soon as one is missing.
const Json* Path(const Json* object, std::initializer_list<std::string_view> names) {
    for (std::string_view name : names) object = object ? object->Find(name) : nullptr;
    return object;
}

const Json::Array& ListOf(const Json* value) {
    static const Json::Array kNone;
    const Json::Array* items = value ? value->AsArray() : nullptr;
    return items ? *items : kNone;
}

// Letters and digits only: Apple writes "Don't" with either apostrophe, and "HUMBLE." with or without its stop.
std::string Plain(std::string_view text) {
    constexpr std::string_view kGeneralPunctuation = "\xE2\x80";  // U+2000 to U+203F, three bytes each
    std::string plain;
    for (std::size_t i = 0; i < text.size(); i++) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (text.substr(i).starts_with(kGeneralPunctuation)) i += 2;
        else if (c >= 0x80 || std::isalnum(c)) plain += static_cast<char>(std::tolower(c));
    }
    return plain;
}

// A search term in an address.
std::string Escaped(std::string_view text) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string escaped;
    for (const char character : text) {
        const auto c = static_cast<unsigned char>(character);
        if (c < 0x80 && std::isalnum(c)) escaped += character;
        else escaped += {'%', kHex[c >> 4], kHex[c & 15]};
    }
    return escaped;
}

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

// One conversation with Apple: the first failure ends it.
class Asked {
public:
    Asked(const Fetch& fetch, const std::string& storefront) : m_fetch(fetch), m_storefront(storefront) {}

    // Null when Apple knows no such thing, and after a failure.
    Json Get(const std::string& path) {
        if (!m_failure.empty()) return Json();
        const HttpResponse answer = CatalogGet(m_fetch, m_storefront + path);
        if (answer.status == kHttpNotFound) return Json();
        std::optional<Json> json = answer.status == kHttpOk ? Json::Parse(answer.text) : std::nullopt;
        if (json) return *std::move(json);
        m_failure = answer.status == 0 ? answer.text : "Apple's catalog answered " + std::to_string(answer.status);
        return Json();
    }
    const std::string& failure() const { return m_failure; }

private:
    const Fetch& m_fetch;
    const std::string& m_storefront;
    std::string m_failure;
};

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
