#pragma once

// A colour a theme gives by mode in one of its variables (--popup-background, --card-background). Pure text.

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "../base/text_util.hpp"
#include "color.hpp"

namespace ampify::theme {

// Nothing for a mode the variable leaves alone.
struct ModeColours {
    std::optional<Argb> light;
    std::optional<Argb> dark;

    bool operator==(const ModeColours&) const = default;
};

// One colour for both modes, or light-dark(<light>, <dark>), where `none` leaves a mode alone. A colour is hexadecimal,
// `transparent` or a `$name` of the palette, as in the theme's rules.
inline ModeColours ModeColoursOf(const std::map<std::string, std::string>& variables, const std::string& name,
                                 const Palette& palette) {
    const auto colour = [&palette](std::string_view raw) -> std::optional<Argb> {
        const std::string_view text = TrimSpace(raw);
        if (text.starts_with('$')) return palette.Find(text.substr(1));
        if (ToLowerAscii(text) == "transparent") return Argb{0x00, 0xFF, 0xFF, 0xFF};
        return ParseColor(text);
    };
    constexpr std::string_view kByMode = "light-dark(";
    auto found = variables.find(name);
    if (found == variables.end()) return {};
    const std::string_view text = TrimSpace(found->second);
    const std::size_t comma = text.find(',');
    if (!text.starts_with(kByMode) || !text.ends_with(')') || comma == std::string_view::npos) {
        const std::optional<Argb> both = colour(text);
        return {both, both};
    }
    return {colour(text.substr(kByMode.size(), comma - kByMode.size())),
            colour(text.substr(comma + 1, text.size() - comma - 2))};
}

}  // namespace ampify::theme
