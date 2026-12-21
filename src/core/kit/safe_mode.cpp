#include "safe_mode.hpp"

#include <utility>

#include "../base/settings.hpp"

namespace ampify {

namespace {

constexpr const char* kUnhealthyKey = "unhealthy_launches";
constexpr const char* kSafeLaunchKey = "safe_launch";

}  // namespace

SafeMode::SafeMode(std::filesystem::path statePath, int maxUnhealthyLaunches)
    : m_statePath(std::move(statePath)), m_maxUnhealthyLaunches(maxUnhealthyLaunches) {}

bool SafeMode::BeginLaunch() {
    bool safe = false;
    std::string error;
    Settings::UpdateFile(m_statePath, [&](Settings& state) {
        int unhealthy = state.GetInt(kUnhealthyKey, 0);
        safe = unhealthy >= m_maxUnhealthyLaunches;
        state.SetInt(kUnhealthyKey, unhealthy + 1);
        state.SetInt(kSafeLaunchKey, safe ? 1 : 0);
    }, error);
    return safe;
}

bool SafeMode::ThisLaunchSafe() const {
    Settings state;
    state.Load(m_statePath);
    return state.GetInt(kSafeLaunchKey, 0) != 0;
}

bool SafeMode::MarkHealthy() {
    std::string error;
    return Settings::UpdateFile(m_statePath, [](Settings& state) { state.SetInt(kUnhealthyKey, 0); }, error);
}

int SafeMode::UnhealthyLaunches() const {
    Settings state;
    state.Load(m_statePath);
    return state.GetInt(kUnhealthyKey, 0);
}

bool SafeMode::IsActive() const {
    return UnhealthyLaunches() >= m_maxUnhealthyLaunches;
}

}  // namespace ampify
