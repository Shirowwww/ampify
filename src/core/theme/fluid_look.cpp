#include "fluid_look.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace ampify::theme {

std::string WriteFluidLook(const FluidLook& look) {
    std::string text(kFluidContent);
    text += kFluidStyles[static_cast<std::size_t>(look.style)];
    text += ";quality=" + std::string(kFluidQualities[static_cast<std::size_t>(look.quality)]);
    std::array<char, 32> number{};
    for (const FluidOption& option : kFluidOptions) {
        std::snprintf(number.data(), number.size(), "=%.6g", static_cast<double>(look.*option.value));
        text += ";" + std::string(option.name) + number.data();
    }
    for (std::uint32_t colour : look.colours) {
        std::snprintf(number.data(), number.size(), ";#%06x", static_cast<unsigned>(colour & 0xFFFFFF));
        text += number.data();
    }
    return text;
}

FluidLook ReadFluidLook(std::string_view image) {
    FluidLook look;
    if (!image.starts_with(kFluidContent)) return look;
    std::string_view rest = image.substr(kFluidContent.size());
    while (!rest.empty()) {
        const std::size_t end = rest.find(';');
        const std::string_view item = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        const std::size_t equal = item.find('=');
        const std::string_view name = item.substr(0, equal);
        const std::string_view value = equal == std::string_view::npos ? std::string_view{} : item.substr(equal + 1);
        if (const auto style = std::find(kFluidStyles.begin(), kFluidStyles.end(), item); style != kFluidStyles.end()) {
            look.style = static_cast<FluidStyle>(style - kFluidStyles.begin());
        } else if (name == "quality") {
            const auto quality = std::find(kFluidQualities.begin(), kFluidQualities.end(), value);
            if (quality != kFluidQualities.end()) look.quality = static_cast<FluidQuality>(quality - kFluidQualities.begin());
        } else if (item.starts_with('#')) {
            std::uint32_t colour = 0;
            std::from_chars(item.data() + 1, item.data() + item.size(), colour, 16);
            if (look.colours.size() < kMostFluidColours) look.colours.push_back(colour & 0xFFFFFF);
        }
        for (const FluidOption& option : kFluidOptions) {
            float number = 0;
            if (name != option.name || std::from_chars(value.data(), value.data() + value.size(), number).ec != std::errc()) continue;
            look.*option.value = std::clamp(number, option.least, option.most);
        }
    }
    return look;
}

}  // namespace ampify::theme
