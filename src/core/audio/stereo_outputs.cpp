#include "stereo_outputs.hpp"

#include "../base/settings_catalog.hpp"
#include "../base/settings_keys.hpp"
#include "../base/text_util.hpp"

namespace ampify::audio {

std::string OutputKey(std::string_view endpointId) {
    const std::size_t open = endpointId.rfind('{');
    if (open == std::string_view::npos || endpointId.empty() || endpointId.back() != '}') return {};
    return ToLowerAscii(endpointId.substr(open + 1, endpointId.size() - open - 2));
}

std::set<std::string> StereoOutputs(const Settings& settings) {
    constexpr std::string_view kFamily = kAtmosOutputFamily;
    std::set<std::string> outputs;
    for (const auto& [key, value] : settings.Values()) {
        if (!key.starts_with(kFamily) || key.size() == kFamily.size()) continue;
        if (ChoiceOf(settings, key) == kAtmosOutputStereo) outputs.insert(ToLowerAscii(key.substr(kFamily.size())));
    }
    return outputs;
}

}  // namespace ampify::audio
