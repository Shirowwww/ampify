#include "ui_vocab.hpp"

#include <algorithm>

#include "../base/json.hpp"

namespace ampify::uivocab {

namespace {

constexpr Placement kPlacements[] = {
    {"topbar", "ui.topbar", Slot::Bar},
    {"playbar", "ui.playbar", Slot::Bar},
    {"sidebar", "ui.sidebar", Slot::Sidebar},
    {"menu-context", "ui.menu", Slot::Menu},
    {"menu-app", "ui.menu", Slot::Menu},
};

Json NamesOf(std::span<const std::string_view> names) {
    Json::Array list;
    for (std::string_view name : names) list.emplace_back(std::string(name));
    return Json(std::move(list));
}

}  // namespace

const Primitive* FindPrimitive(std::string_view name) {
    auto found = std::find_if(std::begin(kPrimitives), std::end(kPrimitives),
                              [&](const Primitive& primitive) { return primitive.name == name; });
    return found == std::end(kPrimitives) ? nullptr : &*found;
}

std::span<const Placement> Placements() { return kPlacements; }

const Placement* FindPlacement(std::string_view name) {
    auto found = std::find_if(std::begin(kPlacements), std::end(kPlacements),
                              [&](const Placement& placement) { return placement.name == name; });
    return found == std::end(kPlacements) ? nullptr : &*found;
}

double DefaultGap(std::string_view primitive, double fallback) {
    const Primitive* found = FindPrimitive(primitive);
    return found && found->gap >= 0 ? found->gap : fallback;
}

std::string VocabularyJson() {
    Json::Array containers;
    Json::Object textAttributes;
    for (const Primitive& primitive : kPrimitives) {
        if (primitive.children) containers.emplace_back(std::string(primitive.name));
        if (!primitive.textAttribute.empty()) {
            textAttributes.emplace_back(std::string(primitive.name), Json(std::string(primitive.textAttribute)));
        }
    }
    Json::Object vocabulary;
    vocabulary.emplace_back("containers", Json(std::move(containers)));
    vocabulary.emplace_back("place", NamesOf(kCommonStyle));
    vocabulary.emplace_back("box", NamesOf(kBoxStyle));
    vocabulary.emplace_back("textAttribute", Json(std::move(textAttributes)));
    vocabulary.emplace_back("maxSubmenuEntries", Json(static_cast<double>(kMaxSubmenuEntries)));
    return Json(std::move(vocabulary)).Dump();
}

}  // namespace ampify::uivocab
