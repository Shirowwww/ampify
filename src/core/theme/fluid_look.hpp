#pragma once
// What a theme asks of `content: fluid(...)`: the style of the folds, how they flow, what the music does to them, their
// colours and how finely they are drawn. One text for the CSS (properties_effects.cpp) and for the drawing
// (src/win/artwork/fluid_scene.*). Portable.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampify::theme {

enum class FluidStyle { Silk, Contour, Bloom };     // ribbons, glossy level lines, soft lobes
enum class FluidQuality { Low, Medium, High };

struct FluidLook {
    FluidStyle style = FluidStyle::Silk;
    FluidQuality quality = FluidQuality::Medium;
    // Percentages, but for `glide`.
    float speed = 100;
    float turbulence = 0;   // small eddies all over, without a hit
    float viscosity = 50;   // 0 runs like water, 100 like honey
    float vortex = 100;     // size of the currents and whirls
    float bass = 100, mids = 100, treble = 0;  // what each part of the music does
    float dynamics = 100;   // how much calmer the quiet parts of a song are, 0 for not at all
    float scale = 100;      // width of the folds
    float relief = 100;     // light and shade of the folds, 0 for flat colours
    float saturation = 100;
    float light = 100;
    float blur = 0;
    float glide = 1.6f;     // seconds from one song's colours to the next
    std::vector<std::uint32_t> colours;  // 0xRRGGBB, instead of the artwork's

    bool operator==(const FluidLook&) const = default;
};

struct FluidOption {
    std::string_view name;
    float FluidLook::*value;
    float least, most;
};
inline constexpr std::array<FluidOption, 14> kFluidOptions{{
    {"speed", &FluidLook::speed, 0, 300},
    {"turbulence", &FluidLook::turbulence, 0, 100},
    {"viscosity", &FluidLook::viscosity, 0, 100},
    {"vortex", &FluidLook::vortex, 40, 200},
    {"bass", &FluidLook::bass, 0, 200},
    {"mids", &FluidLook::mids, 0, 200},
    {"treble", &FluidLook::treble, 0, 200},
    {"dynamics", &FluidLook::dynamics, 0, 200},
    {"scale", &FluidLook::scale, 40, 250},
    {"relief", &FluidLook::relief, 0, 200},
    {"saturation", &FluidLook::saturation, 0, 200},
    {"light", &FluidLook::light, 10, 100},
    {"blur", &FluidLook::blur, 0, 100},
    {"glide", &FluidLook::glide, 0, 10},
}};
inline constexpr std::array<std::string_view, 3> kFluidStyles{"silk", "contour", "bloom"};
inline constexpr std::array<std::string_view, 3> kFluidQualities{"low", "medium", "high"};
inline constexpr std::size_t kMostFluidColours = 8;

// The text of an Image value that stands for the fluid: kFluidContent, then the look.
inline constexpr std::string_view kFluidContent = "fluid:";
std::string WriteFluidLook(const FluidLook& look);
// The look of such a text; the usual one for any other.
FluidLook ReadFluidLook(std::string_view image);

}  // namespace ampify::theme
