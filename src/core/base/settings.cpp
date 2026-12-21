#include "settings.hpp"

#include <cctype>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>

#include "shared_file.hpp"
#include "text_util.hpp"

namespace ampify {

namespace {

// The file was written in text mode, so Windows gave it CRLF lines; the bytes stay the same.
#ifdef _WIN32
constexpr const char* kLineEnd = "\r\n";
#else
constexpr const char* kLineEnd = "\n";
#endif

bool FitsOnOneLine(std::string_view text) { return text.find_first_of("\r\n") == std::string_view::npos; }

// True only when the system says the file is not there: one it refuses to show for now is not missing.
bool IsMissing(const std::filesystem::path& path) {
    std::error_code ignored;
    return std::filesystem::status(path, ignored).type() == std::filesystem::file_type::not_found;
}

// The file opened for reading, in binary: in text mode Windows' runtime ends a file at the first 0x1A character, and
// the next save lost every setting after it. Windows refuses for a moment while another process puts a new content in place.
std::ifstream OpenToRead(const std::filesystem::path& path) {
    constexpr int kTries = 10;
    constexpr std::chrono::milliseconds kPause{5};
    std::ifstream in(path, std::ios::binary);
    for (int tries = 1; !in && tries < kTries && !IsMissing(path); tries++) {
        std::this_thread::sleep_for(kPause);
        in = std::ifstream(path, std::ios::binary);
    }
    return in;
}

}  // namespace

std::optional<bool> ParseToggle(std::string_view text) {
    std::string lowered = ToLowerAscii(text);
    if (lowered == "1" || lowered == "true" || lowered == "on" || lowered == "yes") return true;
    if (lowered == "0" || lowered == "false" || lowered == "off" || lowered == "no") return false;
    return std::nullopt;
}

bool KeepsItsValue(std::string_view text) {
    auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    return FitsOnOneLine(text) && (text.empty() || (!space(text.front()) && !space(text.back())));
}

bool Settings::Load(const std::filesystem::path& path) {
    m_values.clear();
    m_changes.clear();

    // Linux opens a directory as a stream that reads nothing: it must fail like on Windows, or a save would follow.
    std::error_code ignored;
    if (std::filesystem::exists(path, ignored) && !std::filesystem::is_regular_file(path, ignored)) return false;
    std::ifstream in = OpenToRead(path);
    if (!in) return IsMissing(path);

    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) line = std::string(WithoutBom(line));
        first = false;
        std::string trimmed(TrimSpace(line));
        if (trimmed.empty() || trimmed[0] == '#') continue;

        size_t equals = trimmed.find('=');
        if (equals == std::string::npos) continue;

        std::string key(TrimSpace(std::string_view(trimmed).substr(0, equals)));
        std::string value(TrimSpace(std::string_view(trimmed).substr(equals + 1)));
        if (!key.empty()) m_values[key] = value;
    }
    return !in.bad();
}

bool Settings::Save(const std::filesystem::path& path) const {
    std::string text = std::string("# Ampify settings. Edit by hand if you like.") + kLineEnd;
    for (const auto& [key, value] : m_values) text += key + " = " + value + kLineEnd;
    return WriteFileAtomically(path, text) == WriteResult::Written;
}

std::optional<std::string> Settings::Get(const std::string& key) const {
    auto it = m_values.find(key);
    if (it == m_values.end()) return std::nullopt;
    return it->second;
}

std::string Settings::GetString(const std::string& key, const std::string& fallback) const {
    return Get(key).value_or(fallback);
}

bool Settings::GetBool(const std::string& key, bool fallback) const {
    std::optional<std::string> value = Get(key);
    if (!value) return fallback;
    return ParseToggle(*value).value_or(fallback);
}

int Settings::GetInt(const std::string& key, int fallback) const {
    std::optional<std::string> value = Get(key);
    if (!value) return fallback;

    int result = fallback;
    const char* first = value->data();
    const char* last = first + value->size();
    auto [end, error] = std::from_chars(first, last, result);
    if (error != std::errc() || end != last) return fallback;
    return result;
}

double Settings::GetDouble(const std::string& key, double fallback) const {
    std::optional<std::string> value = Get(key);
    if (!value) return fallback;

    double result = fallback;
    const char* first = value->data();
    const char* last = first + value->size();
    auto [end, error] = std::from_chars(first, last, result);
    if (error != std::errc() || end != last) return fallback;
    return result;
}

bool Settings::Set(const std::string& key, const std::string& value) {
    if (!FitsOnOneLine(key) || !FitsOnOneLine(value)) return false;
    m_values[key] = value;
    m_changes[key] = value;
    return true;
}

void Settings::SetBool(const std::string& key, bool value) {
    Set(key, value ? "1" : "0");
}

void Settings::SetInt(const std::string& key, int value) {
    Set(key, std::to_string(value));
}

void Settings::Remove(const std::string& key) {
    m_values.erase(key);
    m_changes[key] = std::nullopt;
}

bool Settings::UpdateFile(const std::filesystem::path& path, const std::function<void(Settings&)>& change,
                          std::string& error) {
    static std::mutex turns;
    std::lock_guard<std::mutex> lock(turns);
    FileTurn turn{path};
    if (!turn.Taken()) {
        error = "in use by another program: " + PathToUtf8(path);
        return false;
    }
    Settings current;
    if (!current.Load(path)) {
        error = "cannot read: " + PathToUtf8(path);
        return false;
    }
    change(current);
    if (!current.Save(path)) {
        error = "cannot write: " + PathToUtf8(path);
        return false;
    }
    return true;
}

bool Settings::UpdateFile(const std::filesystem::path& path, const std::string& key, const std::string& value,
                          std::string& error) {
    if (!FitsOnOneLine(key) || !FitsOnOneLine(value)) {
        error = "value must fit on one line: " + key;
        return false;
    }
    return UpdateFile(path, [&](Settings& settings) { settings.Set(key, value); }, error);
}

bool Settings::SaveChanges(const std::filesystem::path& path, std::string& error) const {
    return UpdateFile(path, [this](Settings& current) {
        for (const auto& [key, value] : m_changes) {
            if (value) {
                current.Set(key, *value);
            } else {
                current.Remove(key);
            }
        }
    }, error);
}

}  // namespace ampify
