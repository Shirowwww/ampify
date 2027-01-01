// Songs of Apple's catalog by their codes and by a search, behind Ampify.music.songs and Ampify.music.search.

#include <string>
#include <vector>

#include "../../src/core/player/catalog_reading.hpp"
#include "../../src/core/player/catalog_songs.hpp"
#include "../pump.hpp"
#include "../service_host.hpp"
#include "../test.hpp"

namespace {

using ampify::HttpHeaders;
using ampify::HttpResponse;
using ampify::Json;
using ampify::appleweb::SongKey;
namespace appleweb = ampify::appleweb;

constexpr char kPage[] = R"(<script src="/assets/index~a.js"> t="eyJa.eyJb.c")";  // the page, and the script with its token

constexpr char kSong[] = R"({"id":"1440881684","type":"songs","attributes":{"name":"HUMBLE.","artistName":"Kendrick Lamar",
    "albumName":"DAMN.","isrc":"USUM71703861","durationInMillis":177000,"contentRating":"explicit","playParams":{"id":"1"},
    "artwork":{"url":"https://is1.mzstatic.com/a/{w}x{h}bb.jpg"}},"relationships":{"albums":{"data":[{"id":"9","attributes":
    {"artistName":"Kendrick Lamar","releaseDate":"2017-04-14","isCompilation":false,"isSingle":false}}]}}})";

struct FakeCatalog {
    std::vector<std::string> asked;
    HttpResponse answer{200, std::string(R"({"data":[)") + kSong + "]}"};

    appleweb::Fetch Fetch() {
        return {[](const std::string&) -> HttpResponse { return {200, kPage}; },
                [this](const std::string& url, const HttpHeaders&) -> HttpResponse {
                    asked.push_back(url);
                    return answer;
                }};
    }
};

Json::Array SongsOf(const HttpResponse& answer) {
    const std::optional<Json> json = Json::Parse(answer.text);
    return json ? appleweb::ListOf(json->Find("songs")) : Json::Array();
}

}  // namespace

TEST_CASE(CatalogSongs_FindsManySongsByTheirCodes) {
    appleweb::ResetCache();
    FakeCatalog apple;
    const Json::Array songs = SongsOf(appleweb::Songs(apple.Fetch(), "us", SongKey::Isrc, {"USUM71703861", "USUM71703079"}));
    CHECK(apple.asked.size() == 1 && apple.asked[0].find("/us/songs?filter%5Bisrc%5D=USUM71703861,USUM71703079&") != std::string::npos);
    CHECK(songs.size() == 1);
    if (songs.size() != 1) return;
    CHECK(appleweb::TextOf(&songs[0], "isrc") == "USUM71703861" && appleweb::TextOf(&songs[0], "rating") == "explicit");
    CHECK(appleweb::TextOf(&songs[0], "albumDate") == "2017-04-14" && appleweb::NumberOf(&songs[0], "durationMs") == 177000);
    CHECK(*songs[0].Find("playable")->AsBool());
    // A song asked again is asked again: what a list was given yesterday may have left the catalog since.
    appleweb::Songs(apple.Fetch(), "us", SongKey::Isrc, {"USUM71703861", "USUM71703079"});
    CHECK(apple.asked.size() == 2);
}

TEST_CASE(CatalogSongs_GivesTheSongsOfAnAlbumByItsCode) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answer.text = std::string(R"({"data":[{"id":"9","attributes":{"artistName":"Kendrick Lamar","isCompilation":true},
        "relationships":{"tracks":{"data":[)") + kSong + R"(,{"id":"7","type":"music-videos"}]}}}],
        "meta":{"filters":{"upc":{"602557611724":[{"id":"9"}],"602557611725":[]}}}})";
    const Json::Array songs = SongsOf(appleweb::Songs(apple.Fetch(), "us", SongKey::Upc, {"602557611724", "602557611725"}));
    CHECK(songs.size() == 1 && appleweb::TextOf(&songs[0], "upc") == "602557611724" && *songs[0].Find("compilation")->AsBool());
}

TEST_CASE(CatalogSongs_SearchesGoAtOnceUpToABurstAndStopWhenAppleRefuses) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answer.text = std::string(R"({"results":{"songs":{"data":[)") + kSong + "]}}}";
    for (int search = 0; search < 60; search++) CHECK(SongsOf(appleweb::SearchSongs(apple.Fetch(), "us", "HUMBLE. Kendrick")).size() == 1);
    const HttpResponse late = appleweb::SearchSongs(apple.Fetch(), "us", "DNA. Kendrick");
    CHECK(late.status == 429 && std::stoi(late.text) > 0 && std::stoi(late.text) <= 2000 && apple.asked.size() == 60);

    appleweb::ResetCache();
    apple.answer = {429, ""};
    CHECK(std::stoi(appleweb::SearchSongs(apple.Fetch(), "us", "HUMBLE.").text) > 20 * 60 * 1000);
    const std::size_t asked = apple.asked.size();
    CHECK(appleweb::SearchSongs(apple.Fetch(), "us", "HUMBLE.").status == 429);
    CHECK(appleweb::CatalogGet(apple.Fetch(), "us/search?types=songs&term=a").status == 429);
    CHECK(apple.asked.size() == asked);
    apple.answer = {200, R"({"data":[]})"};
    CHECK(appleweb::Songs(apple.Fetch(), "us", SongKey::Id, {"1"}).status == 200);  // codes are not searches
    appleweb::ResetCache();
}

TEST_CASE(CatalogSongs_RenewsARefusedToken) {
    appleweb::ResetCache();
    FakeCatalog apple;
    apple.answer = {401, ""};
    CHECK(appleweb::Songs(apple.Fetch(), "us", SongKey::Id, {"1"}).status == 0);
    CHECK(apple.asked.size() == 2);
    appleweb::ResetCache();
}

TEST_CASE(MusicModule_GivesSongsByCodesAndRefusesOthers) {
    appleweb::ResetCache();
    ampify::test::ServiceFixture<> f;
    f.host.httpResponse = {200, kPage};
    f.host.postResponse = {200, std::string(R"({"data":[)") + kSong + "]}"};
    auto element = f.Make("matcher", R"(
        const name = (start) => Promise.resolve().then(start).then(() => "ok", (e) => e.name);
        Ampify.music.songs({ isrc: ["USUM71703861"] }, { size: 100 }).then(async ([song]) => {
            const refused = [await name(() => Ampify.music.songs({ isrc: ["nonsense"] })), await name(() => Ampify.music.songs({})),
                             await name(() => Ampify.music.songs({ upc: Array(26).fill("602557611724") }))];
            Ampify.log([song.id, song.title, song.playable, song.artwork, ...refused].join(" "));
        });
    )", R"("player.read")");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] {
        return f.Logged("1440881684 HUMBLE. true https://is1.mzstatic.com/a/100x100bb.jpg TypeError TypeError RangeError");
    }));
    appleweb::ResetCache();
}
