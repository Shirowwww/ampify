#include "format_detection.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>

namespace atmos {

namespace {

constexpr std::string_view kAudioMarker = "mediaType:'soun'";
constexpr std::string_view kVariantMarker = "contents = \"";
constexpr std::string_view kFlagsMarker = "mFormatFlags: 0x";
constexpr std::array<std::string_view, 2> kLosslessSubtypes = {"mediaSubType:'qlac'", "mediaSubType:'alac'"};
constexpr std::array<std::string_view, 4> kAtmosSubtypes = {"'qec3'", "'ec-3'", "'qc+3'", "'ec+3'"};

}  // namespace

TrackKind ClassifyFormatDescription(std::string_view description) {
    if (description.find(kAudioMarker) == std::string_view::npos) return TrackKind::Unknown;

    for (std::string_view subtype : kAtmosSubtypes) {
        if (description.find(subtype) != std::string_view::npos) return TrackKind::Atmos;
    }
    return TrackKind::Stereo;
}

TrackKind ClassifyDescriptions(const std::vector<std::string>& descriptions) {
    TrackKind result = TrackKind::Unknown;
    for (const std::string& description : descriptions) {
        TrackKind kind = ClassifyFormatDescription(description);
        if (kind == TrackKind::Atmos) return TrackKind::Atmos;
        if (kind == TrackKind::Stereo) result = TrackKind::Stereo;
    }
    return result;
}

std::string VariantIdFromDescription(std::string_view description) {
    size_t open = description.find(kVariantMarker);
    if (open == std::string_view::npos) return {};

    size_t start = open + kVariantMarker.size();
    size_t close = description.find('"', start);
    if (close == std::string_view::npos) return {};
    return std::string(description.substr(start, close - start));
}

int BitDepthFromDescription(std::string_view description) {
    if (description.find(kAudioMarker) == std::string_view::npos) return 0;
    const bool lossless = std::any_of(kLosslessSubtypes.begin(), kLosslessSubtypes.end(), [&](std::string_view subtype) {
        return description.find(subtype) != std::string_view::npos;
    });
    const size_t marker = description.find(kFlagsMarker);
    if (!lossless || marker == std::string_view::npos) return 0;
    const std::string_view digits = description.substr(marker + kFlagsMarker.size());
    unsigned flags = 0;
    if (std::from_chars(digits.data(), digits.data() + digits.size(), flags, 16).ec != std::errc()) return 0;
    switch (flags) {  // kAppleLosslessFormatFlag_16BitSourceData and the next three
        case 1: return 16;
        case 2: return 20;
        case 3: return 24;
        case 4: return 32;
        default: return 0;
    }
}

}  // namespace atmos
