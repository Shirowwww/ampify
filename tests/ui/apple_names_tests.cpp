#include "../../src/core/theme/builtins.hpp"
#include "../../src/core/ui/apple_names.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include "../test.hpp"

namespace names = ampify::apple_ui;

// The zones spell Apple's names in their selectors: renamed in one place only, one of the two would go stale.
TEST_CASE(AppleNames_TheZonesNameTheSameElements) {
    constexpr std::pair<std::string_view, std::string_view> kZones[] = {
        {"sidebar", names::kSidebarSplit},      {"sidebar", names::kSidebarPane},
        {"sidebar-column", names::kSidebarColumn}, {"sidebar-header", names::kSidebarHeader},
        {"navigation", names::kNavigation},     {"content", names::kPagesSplit},
        {"content", names::kPagesRoot},         {"content-frame", names::kPagesFrame},
        {"volume", names::kVolume},             {"transport", names::kTransport},
        {"mini-actions", names::kTransportRow},
    };
    for (const auto& [zone, name] : kZones) {
        const auto selectors = ampify::theme::ClassSelectors(zone);
        CHECK(selectors.has_value());
        const std::string part = "#" + std::string(name);
        CHECK(std::any_of(selectors->begin(), selectors->end(),
                          [&](const std::string& selector) { return selector.find(part) != std::string::npos; }));
    }
}
