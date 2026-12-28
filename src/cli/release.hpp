#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace ampify {

// A release of Ampify, as `ampify update` reads it from its checksums file.
struct ReleaseInfo {
    std::string version;      // "0.2.0"
    std::string archive;      // the package's file name
    std::string archiveUrl;   // beside the checksums file
    std::string sha256;
};

// Reads the checksums file of a release, found at `address`: the package it names gives the version. GitHub's API says
// the same, but answers an internet address 60 times an hour only, which a school or a mobile carrier uses up.
// On failure returns nullopt and writes the reason.
std::optional<ReleaseInfo> ParseRelease(std::string_view checksums, std::string_view address, std::string& error);

// Reads a SHA256SUMS file (`<hex>  <name>` per line, `*` before the name allowed). Keys are file names.
std::map<std::string, std::string> ParseChecksums(std::string_view text);

// Runs `look`, and again after a while as long as it says it was offline: 20, 40 then 60 seconds. `ampify update --auto`
// runs once, at sign-in, where the Wi-Fi may not be up yet. Returns what the last run returned.
int AgainWhileOffline(const std::function<int(bool& offline)>& look, const std::function<void(std::chrono::seconds)>& wait);

}  // namespace ampify
