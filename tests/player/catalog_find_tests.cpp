// The artwork and the page of a name, behind Ampify.music.find: only what bears that name, by that artist.

#include <map>
#include <string>
#include <vector>

#include "../../src/core/player/catalog_find.hpp"
#include "../test.hpp"

namespace {

using ampify::HttpHeaders;
using ampify::HttpResponse;
using ampify::Json;
namespace appleweb = ampify::appleweb;

std::string Entry(const std::string& id, const std::string& name, const std::string& artist = "") {
    return R"({"id":")" + id + R"(","attributes":{"name":")" + name + R"(","artistName":")" + artist +
           R"(","url":"https://music.apple.com/us/x/)" + id +
           R"(","artwork":{"url":"https://is1.mzstatic.com/a/{w}x{h}bb.jpg","bgColor":"1c1814"}}})";
}

std::string Results(const std::string& type, const std::string& entries) {
    return R"({"results":{")" + type + R"(":{"data":[)" + entries + "]}}}";
}

struct FakeSearch {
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
                    return {200, R"({"results":{}})"};
                }};
    }
};

std::string Member(const HttpResponse& answer, const std::string& name) {
    const std::optional<Json> json = Json::Parse(answer.text);
    const Json* found = json ? json->Find("found") : nullptr;
    const Json* value = found ? found->Find(name) : nullptr;
    return value && value->AsString() ? *value->AsString() : "";
}

}  // namespace

TEST_CASE(CatalogFind_TakesTheAlbumOfThatNameByThatArtist) {
    appleweb::ResetCache();
    FakeSearch apple;
    apple.answers["/us/search?types=albums&limit=10&term=DAMN%2E%20Kendrick%20Lamar"] =
        Results("albums", Entry("1", "DAMN. COLLECTORS EDITION.", "Kendrick Lamar") + "," + Entry("2", "Damn", "Someone Else") +
                              "," + Entry("3", "DAMN.", "Kendrick Lamar"));

    const HttpResponse got = appleweb::Find(apple.Fetch(), "us", {"album", "DAMN.", "Kendrick Lamar"});

    CHECK(got.status == 200);
    CHECK(Member(got, "id") == "3");
    CHECK(Member(got, "artwork") == "https://is1.mzstatic.com/a/{w}x{h}bb.jpg");
    CHECK(Member(got, "color") == "#1c1814");
}

TEST_CASE(CatalogFind_AnotherNameIsNeverTaken) {
    appleweb::ResetCache();
    FakeSearch apple;
    apple.answers["term=My%20Demo%20Me"] = Results("songs", Entry("1", "Demo", "Me") + "," + Entry("2", "My Demo", "Them"));

    const HttpResponse got = appleweb::Find(apple.Fetch(), "us", {"song", "My Demo", "Me"});

    CHECK(got.status == 200);
    CHECK(got.text == R"({"found":null})");
}

TEST_CASE(CatalogFind_SeveralArtistsShowTheFirstOne) {
    appleweb::ResetCache();
    FakeSearch apple;
    apple.answers["term=Drake"] = Results("artists", Entry("9", "Drake"));
    apple.answers["term=Tyler%2C%20The%20Creator"] = Results("artists", Entry("7", "Tyler, The Creator"));

    CHECK(Member(appleweb::Find(apple.Fetch(), "us", {"artist", "Drake & 21 Savage", ""}), "id") == "9");
    CHECK(Member(appleweb::Find(apple.Fetch(), "us", {"artist", "Tyler, The Creator", ""}), "id") == "7");
    CHECK(appleweb::FirstCredited("Earth, Wind & Fire") == "Earth");
    CHECK(appleweb::FirstCredited("Kendrick Lamar").empty());
}

TEST_CASE(CatalogFind_AnArtistCreditedWithAGuestIsStillTheirs) {
    const std::optional<Json> song = Json::Parse(Entry("5", "Rich Flex", "Drake & 21 Savage"));
    CHECK(song.has_value());
    CHECK(appleweb::IsWanted({"song", "Rich Flex", "Drake"}, *song));
    CHECK(appleweb::IsWanted({"song", "Rich Flex", "Drake, 21 Savage"}, *song));
    CHECK(appleweb::IsWanted({"song", "Rich Flex", ""}, *song));
    CHECK(!appleweb::IsWanted({"song", "Rich Flex", "SZA"}, *song));
}

TEST_CASE(CatalogFind_CapitalsAndAccentsDoNotHideAName) {
    const std::optional<Json> artist = Json::Parse(Entry("1", "Beyoncé"));
    CHECK(appleweb::IsWanted({"artist", "Beyonce", ""}, *artist));
    CHECK(appleweb::IsWanted({"artist", "BEYONCÉ", ""}, *artist));
    CHECK(!appleweb::IsWanted({"artist", "Beyond", ""}, *artist));
    const std::optional<Json> song = Json::Parse(Entry("2", "Группа крови", "Кино"));
    CHECK(appleweb::IsWanted({"song", "ГРУППА КРОВИ", "КИНО"}, *song));
}

TEST_CASE(CatalogFind_AGuestIsToldHoweverItIsWritten) {
    const std::optional<Json> song = Json::Parse(Entry("5", "Too Good", "Drake"));
    CHECK(appleweb::IsWanted({"song", "Too Good", "Drake Feat. Rihanna"}, *song));
    CHECK(appleweb::IsWanted({"song", "Too Good", "Drake (feat. Rihanna)"}, *song));
    CHECK(appleweb::FirstCredited("Drake Ft. Rihanna") == "Drake");
    CHECK(appleweb::FirstCredited("DRAKE FEATURING RIHANNA") == "DRAKE");
    CHECK(appleweb::FirstCredited("Malcolm X Live").empty());
}

TEST_CASE(CatalogFind_SaysWhenAppleCannotBeReached) {
    appleweb::ResetCache();
    FakeSearch apple;
    apple.status = 500;
    const HttpResponse got = appleweb::Find(apple.Fetch(), "us", {"artist", "SZA", ""});
    CHECK(got.status == 0);
    CHECK(!got.text.empty());
}
