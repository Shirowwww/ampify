#include "platform.hpp"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "../core/base/text_util.hpp"
#include "zip_reader.hpp"

namespace ampify::platform {

namespace {

// Each tool is looked up on PATH by its plain name. Both are part of Windows 10 1803 and later.
// Windows' tar reads its arguments in the ANSI code page, even from a wide command line: a letter that page lacks,
// which the profile folder in every kit path may hold (é under a Korean Windows), became another and the archive was
// not found. So it is given no path at all. Its standard input is the archive file itself, which it reads as one it
// opened by name (a pipe would not do: a zip is read from its end), and it extracts into the folder it runs in.
#ifdef _WIN32
constexpr const char* kZipLister[] = {"tar.exe", "-tf", "-"};
constexpr const char* kZipExtractor[] = {"tar.exe", "-xf", "-"};
constexpr const char* kCurl = "curl.exe";
#else
constexpr const char* kZipLister[] = {"unzip", "-Z1"};
constexpr const char* kZipExtractor[] = {"unzip", "-q", "-n"};
constexpr const char* kCurl = "curl";
#endif

// Reads a file of at most a few megabytes into memory, for the entry list of an archive.
std::vector<std::string> ReadLines(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

// curl waits forever on a connection that went dead. A download under 100 bytes a second for a minute is given up; a
// slow one that still moves goes on.
void AddLimits(std::vector<std::string>& command, int maxSeconds) {
    command.insert(command.end() - 1, {"--connect-timeout", "30", "--speed-limit", "100", "--speed-time", "60"});
    if (maxSeconds > 0) command.insert(command.end() - 1, {"--max-time", std::to_string(maxSeconds)});
}

}  // namespace

std::filesystem::path TemporaryFile(const std::string& stem) {
    static std::atomic<unsigned> counter{0};
    std::random_device device;
    unsigned long long token = (static_cast<unsigned long long>(device()) << 32) ^ device();
    std::string name = stem + "-" + std::to_string(token) + "-" + std::to_string(counter++) + ".tmp";
    return std::filesystem::temp_directory_path() / name;
}

bool ListZip(const std::filesystem::path& archive, std::vector<std::string>& entries, std::string& error) {
    if (const std::optional<std::vector<cli::StoredEntry>> stored = cli::ReadStoredZip(archive)) {
        for (const cli::StoredEntry& entry : *stored) entries.push_back(entry.name);
        return true;
    }
    std::filesystem::path listing = TemporaryFile("ampify-list");
    std::vector<std::string> command(std::begin(kZipLister), std::end(kZipLister));
#ifdef _WIN32
    int code = Run(command, listing, {}, archive);
#else
    command.push_back(PathToUtf8(std::filesystem::absolute(archive)));
    int code = Run(command, listing);
#endif
    if (code != 0) {
        error = "cannot read the archive (tool " + std::string(kZipLister[0]) +
                ", code " + std::to_string(code) + ")";
        std::error_code ec;
        std::filesystem::remove(listing, ec);
        return false;
    }
    entries = ReadLines(listing);
    std::error_code ec;
    std::filesystem::remove(listing, ec);
    return true;
}

bool ExtractZip(const std::filesystem::path& archive, const std::filesystem::path& destination, std::string& error) {
    if (const std::optional<std::vector<cli::StoredEntry>> stored = cli::ReadStoredZip(archive)) {
        return cli::UnpackStoredZip(archive, *stored, destination, error);
    }
    std::vector<std::string> command;
    for (const char* part : kZipExtractor) command.emplace_back(part);
#ifdef _WIN32
    int code = Run(command, {}, destination, archive);
#else
    command.push_back(PathToUtf8(std::filesystem::absolute(archive)));
    command.push_back("-d");
    command.push_back(PathToUtf8(std::filesystem::absolute(destination)));
    int code = Run(command);
#endif
    if (code != 0) {
        error = "extraction failed (code " + std::to_string(code) + ")";
        return false;
    }
    return true;
}

bool DownloadHttps(const std::string& url, const std::filesystem::path& destination, std::string& error,
                   int maxSeconds, bool quiet) {
    std::vector<std::string> command = {kCurl,
                                        "--proto",
                                        "=https",
                                        "--proto-redir",
                                        "=https",
                                        "--fail",
                                        "--silent",
                                        "--location",
                                        "--output",
                                        PathToUtf8(destination),
                                        url};
    if (!quiet) command.insert(command.end() - 1, "--show-error");
    AddLimits(command, maxSeconds);
    int code = Run(command);
    if (code != 0) {
        error = "download failed (code " + std::to_string(code) + "): " + url;
        return false;
    }
    return true;
}

bool DownloadHttpsRange(const std::string& url, std::uint64_t first, std::uint64_t count,
                        const std::filesystem::path& destination, std::string& error, int maxSeconds) {
    if (count == 0) {
        error = "nothing to download";
        return false;
    }
    std::vector<std::string> command = {kCurl, "--proto", "=https", "--proto-redir", "=https", "--fail", "--silent",
                                        "--show-error", "--location", "--range",
                                        std::to_string(first) + "-" + std::to_string(first + count - 1),
                                        "--max-filesize", std::to_string(count), "--output", PathToUtf8(destination),
                                        url};
    AddLimits(command, maxSeconds);
    int code = Run(command);
    if (code != 0) {
        error = "download failed (code " + std::to_string(code) + "): " + url;
        return false;
    }
    return true;
}

bool ToolWorks(const std::vector<std::string>& command) {
    std::filesystem::path scratch = TemporaryFile("tool");
    int code = Run(command, scratch);
    std::error_code ec;
    std::filesystem::remove(scratch, ec);
    return code == 0;
}

}  // namespace ampify::platform
