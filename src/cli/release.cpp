#include "release.hpp"

#include "../core/extensions/manifest.hpp"
#include "release_facts.hpp"
#include "sha256.hpp"

namespace ampify {

std::optional<ReleaseInfo> ParseRelease(std::string_view checksums, std::string_view address, std::string& error) {
    for (const auto& [name, sha256] : ParseChecksums(checksums)) {
        if (name.size() <= kPackagePrefix.size() + kPackageSuffix.size() || !name.starts_with(kPackagePrefix) ||
            !name.ends_with(kPackageSuffix)) {
            continue;
        }
        const std::string version =
            name.substr(kPackagePrefix.size(), name.size() - kPackagePrefix.size() - kPackageSuffix.size());
        if (!IsReleaseVersion(version)) {
            error = "invalid release version: " + version;
            return std::nullopt;
        }
        return ReleaseInfo{version, name, std::string(address.substr(0, address.rfind('/') + 1)) + name, sha256};
    }
    error = "the release does not contain " + std::string(kPackagePrefix) + "<version>" + std::string(kPackageSuffix);
    return std::nullopt;
}

std::map<std::string, std::string> ParseChecksums(std::string_view text) {
    std::map<std::string, std::string> sums;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        start = end + 1;

        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        size_t space = line.find(' ');
        if (space == std::string_view::npos) continue;

        std::string_view hash = line.substr(0, space);
        std::string_view name = line.substr(space + 1);
        // sha256sum writes two spaces (text mode) or a space and '*' (binary mode) before the name.
        while (!name.empty() && (name.front() == ' ' || name.front() == '*')) name.remove_prefix(1);
        if (!IsSha256Hex(hash) || name.empty()) continue;
        sums[std::string(name)] = std::string(hash);
    }
    return sums;
}

int AgainWhileOffline(const std::function<int(bool& offline)>& look, const std::function<void(std::chrono::seconds)>& wait) {
    constexpr std::chrono::seconds kPauses[] = {std::chrono::seconds(20), std::chrono::seconds(40), std::chrono::seconds(60)};
    bool offline = false;
    int code = look(offline);
    for (std::chrono::seconds pause : kPauses) {
        if (!offline) break;
        wait(pause);
        offline = false;
        code = look(offline);
    }
    return code;
}

}  // namespace ampify
