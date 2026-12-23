// The explicit or clean version of a song, behind Ampify.music.twin: from the album's other versions, else by search,
// against a small stand-in for Apple's catalog.

#include <map>
#include <string>
#include <vector>

#include "../../src/core/player/song_twin.hpp"
#include "../test.hpp"

namespace {

using ampify::HttpHeaders;
using ampify::HttpResponse;
using ampify::Json;
namespace appleweb = ampify::appleweb;

std::string Song(const std::string& id, const std::string& title, const std::string& rating, int ms = 200000,
                 const std::string& artist = "Some Rapper") {
    return R"({"id":")" + id + R"(","type":"songs","attributes":{"name":")" + title + R"(","artistName":")" + artist +
           R"(","albumName":"An Album","contentRating":")" + rating + R"(","durationInMillis":)" + std::to_string(ms) + "}}";
}

std::string Version(const std::string& id, const std::string& name, const std::string& rating, int songs) {
    return R"({"id":")" + id + R"(","attributes":{"name":")" + name + R"(","contentRating":")" + rating +
           R"(","trackCount":)" + std::to_string(songs) + "}}";
}

// The clean song 11 of the clean album 1, as Apple answers it.
const std::string kCleanSong =
    R"({"data":[{"id":"11","type":"songs","attributes":{"name":"Don’t Stop","artistName":"Some Rapper","contentRating":"clean",)"
    R"("durationInMillis":200000},"relationships":{"albums":{"data":[{"id":"1"}]}}}]})";

struct FakeCatalog {
    std::map<std::string, std::string> answers;  // by the end of the address
    std::vector<std::string> asked;
    int status = 200;

    appleweb::Fetch Fetch() {
        return {[](const std::string& url) -> HttpResponse {
                    if (url.ends_with("/us/browse")) return {200, R"(<script src="/assets/index~a.js">)"};
                    return {200, R"(t="eyJa.eyJb.c")"};
                },
                [this](const std::string& url, const HttpHeaders&) -> HttpResponse {
                    asked.push_back(url);
                    if (status != 200) return {status, ""};
                    for (const auto& [end, text] : answers) {
                        if (url.ends_with(end)) return {200, text};
                    }
                    return {404, ""};
                }};
    }
};

std::string TwinId(const HttpResponse& answer) {
    const std::optional<Json> json = Json::Parse(answer.text);
    const Json* twin = json ? json->Find("twin") : nullptr;
    const Json* id = twin ? twin->Find("id") : nullptr;
    return id && id->AsString() ? *id->AsString() : "";
}

}  // namespace

TEST_CASE(SongTwin_ComesFromTheSameAlbumInTheOtherVersion) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answers["/us/songs/11?include=albums"] = kCleanSong;
    apple.answers["/us/albums/1?views=other-versions"] =
        R"({"data":[{"id":"1","attributes":{"name":"An Album","trackCount":12},"views":{"other-versions":{"data":[)" +
        Version("2", "An Album (Deluxe)", "explicit", 12) + "," + Version("3", "An Album", "explicit", 14) + "," +
        Version("4", "An Album", "explicit", 12) + "," + Version("5", "An Album", "clean", 12) + "]}}}]}";
    apple.answers["/us/albums?ids=4,3,2&include=tracks"] =
        R"({"data":[{"id":"2","relationships":{"tracks":{"data":[)" + Song("21", "Don't Stop", "explicit") +
        R"(]}}},{"id":"4","relationships":{"tracks":{"data":[)" + Song("41", "Don't Stop (Remix)", "explicit") + "," +
        Song("42", "Don't Stop", "clean") + "," + Song("43", "Don't Stop", "explicit", 202000) + "]}}}]}";

    const HttpResponse got = appleweb::Twin(apple.Fetch(), "us", "11", "explicit");

    CHECK(got.status == 200);
    CHECK(TwinId(got) == "43");
    const std::size_t asked = apple.asked.size();
    CHECK(asked == 3);
    CHECK(TwinId(appleweb::Twin(apple.Fetch(), "us", "11", "explicit")) == "43");
    CHECK(apple.asked.size() == asked);  // kept
}

TEST_CASE(SongTwin_IsSearchedByTitleAndArtistWhenNoAlbumHasIt) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answers["/us/songs/11?include=albums"] = kCleanSong;
    apple.answers["term=Don%E2%80%99t%20Stop%20Some%20Rapper"] =
        R"({"results":{"songs":{"data":[)" + Song("61", "Don't Stop", "explicit", 200000, "Another One") + "," +
        Song("62", "Don't Stop", "explicit", 260000) + "," + Song("63", "Don't Stop", "explicit") + "]}}}";
    CHECK(TwinId(appleweb::Twin(apple.Fetch(), "us", "11", "explicit")) == "63");
}

TEST_CASE(SongTwin_IsNothingForASongInTheWantedVersionAlready) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answers["/us/songs/11?include=albums"] = kCleanSong;
    const HttpResponse got = appleweb::Twin(apple.Fetch(), "us", "11", "clean");
    CHECK(got.status == 200);
    CHECK(got.text == R"({"twin":null})");
    CHECK(apple.asked.size() == 1);
}

TEST_CASE(SongTwin_SaysWhyWhenAppleDoesNotAnswer) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.status = 503;
    const HttpResponse got = appleweb::Twin(apple.Fetch(), "us", "11", "explicit");
    CHECK(got.status == 0);
    CHECK(got.text.find("503") != std::string::npos);
    CHECK(apple.asked.size() == 1);
}
