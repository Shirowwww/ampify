#include "licence_file.hpp"

#include <string>
#include <system_error>

#include "../base/text_util.hpp"
#include "kit_layout.hpp"

namespace ampify {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kLicenceSuffix = ".msprhw.hds";

std::string ExtensionOf(const fs::path& path) { return ToLowerAscii(PathToUtf8(path.extension())); }

}  // namespace

LicenceVerdict DecideLicenceFile(bool enabled, bool agentRunning, bool online, Downloads downloads) {
    if (!enabled) return LicenceVerdict::SettingOff;
    if (agentRunning) return LicenceVerdict::AgentRuns;
    if (!online) return LicenceVerdict::Offline;
    if (downloads == Downloads::Found) return LicenceVerdict::SongsDownloaded;
    if (downloads == Downloads::Unknown) return LicenceVerdict::SearchTooLong;
    return LicenceVerdict::Rename;
}

const char* DescribeLicenceVerdict(LicenceVerdict verdict) {
    switch (verdict) {
        case LicenceVerdict::Rename: return "renamed, Apple Music starts a new one";
        case LicenceVerdict::SettingOff: return "left alone, apple.licenceFile is off";
        case LicenceVerdict::AgentRuns: return "left alone, a library agent still runs";
        case LicenceVerdict::Offline: return "left alone, this PC is offline";
        case LicenceVerdict::SongsDownloaded: return "left alone, songs are downloaded for offline use";
        case LicenceVerdict::SearchTooLong: return "left alone, the Music folder could not be searched for downloaded songs in time";
    }
    return "left alone";
}

std::optional<fs::path> LargeLicenceFile(const fs::path& folder) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::string name = ToLowerAscii(PathToUtf8(it->path().filename()));
        if (!name.ends_with(kLicenceSuffix)) continue;
        std::error_code sizeError;
        std::uintmax_t size = it->file_size(sizeError);
        if (!sizeError && size > kLicenceFileLimit) return it->path();
    }
    return std::nullopt;
}

Downloads FindDownloads(const fs::path& musicFolder, std::chrono::milliseconds budget) {
    const auto deadline = std::chrono::steady_clock::now() + budget;
    if (musicFolder.empty()) return Downloads::Unknown;  // Windows did not say where it is
    std::error_code error;
    if (!fs::exists(musicFolder, error)) return error ? Downloads::Unknown : Downloads::None;
    fs::recursive_directory_iterator it(musicFolder, fs::directory_options::skip_permission_denied, error), end;
    for (; !error && it != end; it.increment(error)) {
        if (std::chrono::steady_clock::now() >= deadline) return Downloads::Unknown;
        std::string extension = ExtensionOf(it->path());
        if (extension == ".movpkg" || extension == ".m4p") return Downloads::Found;
        if (extension == ".musiclibrary") it.disable_recursion_pending();  // the library itself: thousands of artworks
    }
    return error ? Downloads::Unknown : Downloads::None;
}

std::error_code SetLicenceFileAside(const fs::path& file) {
    fs::path aside = file;
    aside += ".old";
    std::error_code error;
    fs::rename(file, aside, error);
    return error;
}

}  // namespace ampify
