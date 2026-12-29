#pragma once

// The corner radius the applied theme and snippets give their panels, their --panel-radius, which Ampify's own panels
// (Ampify.ui.panel) follow: their frame takes it, and nothing inside takes a larger one, so square corners (the
// Corners snippet) reach the song panel too. Their --popup-background with it, the colour of a panel that floats over
// the pages. Published by the theme service, read by the interface's.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "../base/text_util.hpp"
#include "../theme/color.hpp"

namespace ampify {

inline std::atomic<double>& PublishedPanelRadiusSlot() {
    static std::atomic<double> radius{std::numeric_limits<double>::quiet_NaN()};
    return radius;
}

// The number at the start of a resolved variable ("16", "16px", "0"); nothing for any other text.
inline std::optional<double> PanelRadiusOf(const std::map<std::string, std::string>& variables) {
    auto found = variables.find("panel-radius");
    if (found == variables.end()) return std::nullopt;
    try {
        size_t used = 0;
        double value = std::stod(found->second, &used);
        if (used == 0 || !std::isfinite(value) || value < 0) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

inline void PublishPanelRadius(std::optional<double> radius) {
    PublishedPanelRadiusSlot().store(radius ? *radius : std::numeric_limits<double>::quiet_NaN());
}

inline std::optional<double> PublishedPanelRadius() {
    double radius = PublishedPanelRadiusSlot().load();
    if (std::isnan(radius)) return std::nullopt;
    return radius;
}

// The colour of a floating panel drawn in the light mode and in the dark one; nothing where the theme names none.
struct PanelBackground {
    std::optional<theme::Argb> light;
    std::optional<theme::Argb> dark;

    bool operator==(const PanelBackground&) const = default;
};

// One colour for both modes, or light-dark(<light>, <dark>), where `none` leaves a mode to the theme's menus.
inline PanelBackground PanelBackgroundOf(const std::map<std::string, std::string>& variables) {
    constexpr std::string_view kByMode = "light-dark(";
    auto found = variables.find("popup-background");
    if (found == variables.end()) return {};
    const std::string_view text = TrimSpace(found->second);
    const std::size_t comma = text.find(',');
    if (!text.starts_with(kByMode) || !text.ends_with(')') || comma == std::string_view::npos) {
        const std::optional<theme::Argb> both = theme::ParseColor(text);
        return {both, both};
    }
    return {theme::ParseColor(TrimSpace(text.substr(kByMode.size(), comma - kByMode.size()))),
            theme::ParseColor(TrimSpace(text.substr(comma + 1, text.size() - comma - 2)))};
}

// Each colour packed as 0xAARRGGBB, 0 for none: a panel nothing paints could not be read.
inline std::atomic<std::uint32_t>& PublishedPanelBackgroundSlot(bool dark) {
    static std::atomic<std::uint32_t> light{0};
    static std::atomic<std::uint32_t> night{0};
    return dark ? night : light;
}

inline void PublishPanelBackground(const PanelBackground& background) {
    const auto pack = [](const std::optional<theme::Argb>& colour) -> std::uint32_t {
        if (!colour) return 0;
        return (std::uint32_t{colour->a} << 24) | (std::uint32_t{colour->r} << 16) | (std::uint32_t{colour->g} << 8) | colour->b;
    };
    PublishedPanelBackgroundSlot(false).store(pack(background.light));
    PublishedPanelBackgroundSlot(true).store(pack(background.dark));
}

inline std::optional<theme::Argb> PublishedPanelBackground(bool dark) {
    const std::uint32_t packed = PublishedPanelBackgroundSlot(dark).load();
    if (packed == 0) return std::nullopt;
    const auto channel = [packed](int shift) { return static_cast<std::uint8_t>(packed >> shift); };
    return theme::Argb{channel(24), channel(16), channel(8), channel(0)};
}

}  // namespace ampify
