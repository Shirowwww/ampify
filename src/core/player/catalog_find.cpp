#include "catalog_find.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "../base/text_util.hpp"
#include "catalog_reading.hpp"

namespace ampify::appleweb {

namespace {

constexpr int kHttpOk = 200;

// One of the artists credited, or all of them: a library may name "Drake" what Apple credits to "Drake & 21 Savage".
bool SameArtists(const std::string& ours, const std::string& theirs) {
    const std::string a = Plain(ours);
    const std::string b = Plain(theirs);
    if (a == b) return true;
    const std::string first = Plain(FirstCredited(ours));
    const std::string theirFirst = Plain(FirstCredited(theirs));
    return (!first.empty() && (first == b || first == theirFirst)) || (!theirFirst.empty() && theirFirst == a);
}

// The first match of a search, null without one.
Json Searched(Asked& apple, const Wanted& wanted) {
    const std::string types = wanted.kind + "s";
    const std::string words = wanted.artist.empty() ? wanted.name : wanted.name + " " + wanted.artist;
    const Json answer = apple.Get("/search?types=" + types + "&limit=10&term=" + Escaped(words));
    const Json::Array& found = ListOf(Path(&answer, {"results", types, "data"}));
    const auto match = std::find_if(found.begin(), found.end(), [&](const Json& entry) { return IsWanted(wanted, entry); });
    return match == found.end() ? Json() : *match;
}

Json Shown(const Json& resource) {
    const Json* attributes = resource.Find("attributes");
    const Json* artwork = Path(attributes, {"artwork"});
    const std::string color = TextOf(artwork, "bgColor");
    return Json(Json::Object{{"id", Json(TextOf(&resource, "id"))},
                             {"name", Json(TextOf(attributes, "name"))},
                             {"artist", Json(TextOf(attributes, "artistName"))},
                             {"url", Json(TextOf(attributes, "url"))},
                             {"artwork", Json(TextOf(artwork, "url"))},
                             {"color", Json(color.empty() ? "" : "#" + color)}});
}

}  // namespace

std::string FirstCredited(std::string_view artists) {
    std::size_t cut = artists.find(" x ");  // as written: "Malcolm X" is one name
    const std::string lower = ToLowerAscii(artists);
    for (const std::string_view between : {" & ", ", ", " feat. ", " ft. ", " (feat. ", " (ft. ", " featuring ", " / "}) {
        cut = std::min(cut, lower.find(between));
    }
    return cut == std::string_view::npos ? std::string() : std::string(artists.substr(0, cut));
}

bool IsWanted(const Wanted& wanted, const Json& resource) {
    const Json* attributes = resource.Find("attributes");
    const std::string name = TextOf(attributes, "name");
    const std::string plain = Plain(wanted.name);
    // A name made of signs alone ("÷" is a letter to Plain, "!!!" is not) has to match as it is written.
    if (plain.empty() ? name != wanted.name : Plain(name) != plain) return false;
    return wanted.kind == "artist" || wanted.artist.empty() || SameArtists(wanted.artist, TextOf(attributes, "artistName"));
}

HttpResponse Find(const Fetch& fetch, const std::string& storefront, const Wanted& wanted) {
    Asked apple(fetch, storefront);
    Json found = Searched(apple, wanted);
    // Several artists are no one's page: the first one's stands for them.
    if (const std::string first = FirstCredited(wanted.name); found.IsNull() && wanted.kind == "artist" && !first.empty()) {
        found = Searched(apple, {wanted.kind, first, ""});
    }
    if (!apple.failure().empty()) return {0, apple.failure()};
    return {kHttpOk, Json(Json::Object{{"found", found.IsNull() ? Json() : Shown(found)}}).Dump()};
}

}  // namespace ampify::appleweb
