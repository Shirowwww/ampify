#include "injection_policy.hpp"

namespace ampify {

namespace {

// "version 1.1792.39942.0 (family 1.1792 tested)", or "(not tested yet, its player matches)" for a build of a family
// no one tried: what the log, ampify doctor and ampify versions all say.
std::string Accepted(std::string_view appVersion, std::span<const std::string_view> known) {
    if (IsKnownAppVersion(appVersion, known)) {
        return "version " + std::string(appVersion) + " (family " + std::string(AppVersionFamily(appVersion)) + " tested)";
    }
    return "version " + std::string(appVersion) + " (not tested yet, its player matches)";
}

}  // namespace

PolicyVerdict DecideInjection(std::string_view appVersion, bool safeMode, const BuildSignature& signature,
                              std::span<const std::string_view> known) {
    if (safeMode) return {false, "safe mode active: Apple Music starts without the kernel", OffCause::SafeMode};
    if (appVersion.empty()) return {false, "Apple Music version not found: Apple Music starts without the kernel"};
    if (!SignatureMatches(signature)) {
        return {false, DescribeSignature(signature) + ": Apple Music starts without the kernel",
                OffCause::WrongExports};
    }
    return {true, Accepted(appVersion, known) + ": kernel injected"};
}

PolicyVerdict DecideKernel(ProcessRole role, std::string_view appVersion, const BuildSignature& signature,
                           std::span<const std::string_view> known) {
    if (role == ProcessRole::Unknown) return {false, "process not concerned: kernel inactive"};
    if (appVersion.empty()) return {false, "Apple Music version not found: kernel inactive"};
    if (!SignatureMatches(signature)) return {false, DescribeSignature(signature) + ": kernel inactive"};
    return {true, Accepted(appVersion, known)};
}

}  // namespace ampify
