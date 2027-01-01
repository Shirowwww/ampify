#include "reliability.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <system_error>
#include <utility>

#include "../base/text_util.hpp"
#include "../ui/ui_watchdog.hpp"

namespace ampify {

namespace {

constexpr uint64_t kMegabyte = 1024 * 1024;

struct ConflictRule {
    const char* id;
    const char* name;
    const char* prefix;  // of the lower-case image name
    const char* exact;   // or the whole lower-case image name
    const char* advice;
};

// MSI Afterburner alone draws nothing in other programs: its on-screen display is RivaTuner's, so only RTSS counts.
constexpr std::array<ConflictRule, 2> kConflicts = {{
    {"3dconnexion", "3Dconnexion 3DxWare (SpaceMouse, CadMouse)", "3dx", nullptr,
     "Apple Music closes as soon as the driver reaches it. Add <ExecutableName>AppleMusic.exe</ExecutableName> to "
     "C:\\Program Files\\3Dconnexion\\3DxWare\\3DxWinCore\\Cfg\\IgnoredApps.xml (as an administrator), then start "
     "Apple Music again"},
    {"rivatuner", "RivaTuner Statistics Server (MSI Afterburner's on-screen display)", nullptr, "rtss.exe",
     "add AppleMusic.exe as an application profile in RivaTuner with Application detection level set to None"},
}};

bool Matches(const ConflictRule& rule, const std::string& image) {
    if (rule.exact) return image == rule.exact;
    std::string_view prefix(rule.prefix);
    return image.size() > prefix.size() && image.compare(0, prefix.size(), prefix) == 0 &&
           image.size() > 4 && image.compare(image.size() - 4, 4, ".exe") == 0;
}

}  // namespace

std::string SlowCallLog::Record(std::string_view what, int64_t ms, bool onInterfaceThread) {
    if (ms < kSlowCallMs) return {};
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_lines >= kSlowCallLines) return {};
    ++m_lines;
    std::string line = "Network: " + std::string(what) + " took " + std::to_string(ms) + " ms";
    if (onInterfaceThread) line += ", on the interface thread";
    if (m_lines == kSlowCallLines) line += " (further slow network calls are not logged)";
    return line;
}

MemoryWatch::MemoryWatch(std::string process) : m_process(std::move(process)) {}

std::string MemoryWatch::Check(uint64_t privateBytes, uint64_t inRam) {
    if (privateBytes == 0) return {};
    bool first = m_nextStep == 0;
    if (!first && privateBytes < m_nextStep) return {};
    m_nextStep = (privateBytes / kMemoryStepBytes + 1) * kMemoryStepBytes;
    std::string size = std::to_string(privateBytes / kMegabyte) + " MB";
    if (inRam > 0) size += ", " + std::to_string(inRam / kMegabyte) + " MB of it in RAM";
    return "Memory: " + m_process + (first ? " uses " : " grew to ") + size;
}

std::vector<KnownConflict> FindKnownConflicts(const std::vector<std::string>& processes, bool threeDxIgnoresAppleMusic) {
    std::vector<KnownConflict> found;
    for (const ConflictRule& rule : kConflicts) {
        if (threeDxIgnoresAppleMusic && std::string_view(rule.id) == "3dconnexion") continue;
        for (const std::string& process : processes) {
            if (!Matches(rule, ToLowerAscii(process))) continue;
            found.push_back({rule.id, rule.name, rule.advice});
            break;
        }
    }
    return found;
}

bool IgnoredAppsListsAppleMusic(std::string_view xml) {
    const std::string text = ToLowerAscii(xml);
    constexpr std::string_view open = "<executablename>";
    constexpr std::string_view close = "</executablename>";
    for (size_t at = text.find(open); at != std::string::npos; at = text.find(open, at + 1)) {
        size_t begin = at + open.size();
        size_t end = text.find(close, begin);
        if (end == std::string::npos) return false;
        if (TrimSpace(std::string_view(text).substr(begin, end - begin)) == "applemusic.exe") return true;
    }
    return false;
}

bool ThreeDxIgnoresAppleMusic(const std::filesystem::path& programFiles) {
    std::optional<std::string> text =
        ReadWholeFile(programFiles / "3Dconnexion" / "3DxWare" / "3DxWinCore" / "Cfg" / "IgnoredApps.xml");
    return text && IgnoredAppsListsAppleMusic(*text);
}

std::vector<std::string> RecentAppleCrashDumps(const std::filesystem::path& folder, int days) {
    namespace fs = std::filesystem;
    const auto since = fs::file_time_type::clock::now() - std::chrono::hours(24) * days;
    std::vector<std::pair<fs::file_time_type, std::string>> found;
    std::error_code ec;
    fs::directory_iterator end;
    // Incrementing with an error_code: a file that vanishes mid-listing must not throw.
    for (fs::directory_iterator it(folder, ec); !ec && it != end; it.increment(ec)) {
        const fs::path& path = it->path();
        std::string name = ToLowerAscii(PathToUtf8(path.filename()));
        bool apple = name.rfind("applemusic.exe.", 0) == 0 || name.rfind("amplibraryagent.exe.", 0) == 0;
        if (!apple || ToLowerAscii(PathToUtf8(path.extension())) != ".dmp") continue;
        std::error_code timeError;
        fs::file_time_type written = it->last_write_time(timeError);
        if (!timeError && written >= since) found.emplace_back(written, PathToUtf8(path.filename()));
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::string> names;
    for (const auto& item : found) names.push_back(item.second);
    return names;
}

bool CrashDumpsAreRecorded(const std::filesystem::path& folder) {
    std::error_code ec;
    return std::filesystem::is_directory(folder, ec);
}

namespace {

constexpr std::string_view kStallStart = "UI thread stalled ";

bool StartsWith(std::string_view text, std::string_view start) { return text.substr(0, start.size()) == start; }

// The message of a log line, after its "[12:34:56.789] " stamp.
std::string_view MessageOf(std::string_view line) {
    if (!line.empty() && line.front() == '[') {
        size_t end = line.find("] ");
        if (end != std::string_view::npos) return line.substr(end + 2);
    }
    return line;
}

}  // namespace

bool IsStackLogLine(std::string_view line) { return StartsWith(MessageOf(line), kStackLineStart); }

bool IsFreezeLogLine(std::string_view line) {
    std::string_view message = MessageOf(line);
    if (StartsWith(message, kStallStart) || StartsWith(message, "UI watchdog, last minute: ")) return true;
    if (IsStackLogLine(line)) return true;
    if (StartsWith(message, "Memory: ")) return true;
    return StartsWith(message, "Network: ") && message.find(" took ") != std::string_view::npos;
}

FreezeDigest DigestFreezeLog(std::string_view logText) {
    FreezeDigest digest;
    while (!logText.empty()) {
        size_t end = logText.find('\n');
        std::string_view line = logText.substr(0, end);
        logText = end == std::string_view::npos ? std::string_view() : logText.substr(end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!IsFreezeLogLine(line)) continue;
        digest.lines.emplace_back(line);
        std::string_view message = MessageOf(line);
        if (!StartsWith(message, kStallStart)) continue;
        digest.stalls++;
        int64_t ms = std::strtoll(std::string(message.substr(kStallStart.size())).c_str(), nullptr, 10);
        digest.worstStallMs = std::max(digest.worstStallMs, ms);
    }
    return digest;
}

}  // namespace ampify
