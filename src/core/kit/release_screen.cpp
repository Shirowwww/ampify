#include "release_screen.hpp"

#include <array>
#include <charconv>
#include <optional>
#include <utility>

#include "../base/json.hpp"
#include "whats_new.hpp"

namespace ampify {

namespace {

// A text of the file: the same in every language, or one by language code.
std::string TextIn(const Json* value, std::string_view language) {
    if (!value) return {};
    if (const std::string* same = value->AsString()) return *same;
    for (std::string_view code : {language, std::string_view("en")}) {
        const Json* found = value->Find(code);
        if (const std::string* text = found ? found->AsString() : nullptr; text && !text->empty()) return *text;
    }
    return {};
}

double NumberOf(const Json& object, std::string_view key) {
    const Json* value = object.Find(key);
    const double* number = value ? value->AsNumber() : nullptr;
    return number ? *number : 0;
}

ReleaseScene SceneOf(const Json* value, std::string_view language) {
    using Kind = ReleaseScene::Kind;
    constexpr std::array<std::pair<std::string_view, Kind>, 9> kKinds{{
        {"cover", Kind::Cover}, {"number", Kind::Number}, {"tiles", Kind::Tiles}, {"card", Kind::Card}, {"icon", Kind::Icon},
        {"looks", Kind::Looks}, {"bars", Kind::Bars}, {"lyrics", Kind::Lyrics}, {"window", Kind::Window}}};
    ReleaseScene scene;
    if (!value) return scene;
    const std::string kind = TextIn(value->Find("kind"), language);
    for (const auto& [name, known] : kKinds) {
        if (name == kind) scene.kind = known;
    }
    scene.from = NumberOf(*value, "from");
    scene.to = NumberOf(*value, "to");
    scene.unit = TextIn(value->Find("unit"), language);
    scene.title = TextIn(value->Find("title"), language);
    scene.detail = TextIn(value->Find("detail"), language);
    scene.button = TextIn(value->Find("button"), language);
    const std::string glyph = TextIn(value->Find("glyph"), language);
    std::uint32_t code = 0;
    std::from_chars(glyph.data(), glyph.data() + glyph.size(), code, 16);
    scene.glyph = static_cast<char32_t>(code);
    if (scene.kind == Kind::Icon && !scene.glyph) scene.kind = Kind::Cover;
    return scene;
}

ReleaseTarget TargetOf(const Json* value) {
    const std::string* name = value ? value->AsString() : nullptr;
    if (!name) return ReleaseTarget::None;
    if (*name == "marketplace") return ReleaseTarget::Marketplace;
    return *name == "settings" ? ReleaseTarget::Settings : ReleaseTarget::None;
}

const Json::Array* ListIn(const Json& object, std::string_view key) {
    const Json* list = object.Find(key);
    return list ? list->AsArray() : nullptr;
}

void AddHighlights(ReleaseScreen& screen, const Json& release, std::string_view language) {
    const Json::Array* items = ListIn(release, "highlights");
    if (!items) return;
    for (const Json& item : *items) {
        if (screen.highlights.size() == kMostHighlights) return;
        ReleaseHighlight highlight{TextIn(item.Find("title"), language), TextIn(item.Find("text"), language),
                                   SceneOf(item.Find("scene"), language), TargetOf(item.Find("opens"))};
        if (!highlight.title.empty()) screen.highlights.push_back(std::move(highlight));
    }
}

}  // namespace

ReleaseScreen ReadReleaseScreen(std::string_view json, std::string_view language, std::string_view previous,
                                std::string_view current) {
    ReleaseScreen screen{std::string(current), {}};
    std::optional<Json> file = Json::Parse(json);
    const Json::Array* releases = file ? ListIn(*file, "releases") : nullptr;
    if (!releases) return screen;
    for (const Json& release : *releases) {
        const std::string version = TextIn(release.Find("version"), language);
        if (version == current || IsNewSince(version, previous, current)) AddHighlights(screen, release, language);
    }
    return screen;
}

std::string NewestReleaseIn(std::string_view json) {
    std::optional<Json> file = Json::Parse(json);
    const Json::Array* releases = file ? ListIn(*file, "releases") : nullptr;
    return releases && !releases->empty() ? TextIn(releases->front().Find("version"), "en") : std::string();
}

}  // namespace ampify
