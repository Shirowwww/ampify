#include "reload.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

#include "../extensions/element_ref.hpp"
#include "../base/text_util.hpp"

namespace ampify {

namespace {

// "rescan" stands alone; each other verb is followed by a space and its target.
constexpr std::string_view kRescan = "rescan";
constexpr std::pair<std::string_view, ReloadRequest::Action> kVerbs[] = {
    {"start", ReloadRequest::Action::Start},
    {"stop", ReloadRequest::Action::Stop},
    {"restart", ReloadRequest::Action::Restart},
};

std::optional<ReloadRequest> ParseLine(std::string_view line) {
    line = TrimSpace(line);
    if (line == kRescan) return ReloadRequest{ReloadRequest::Action::Rescan, ""};

    for (const auto& [verb, action] : kVerbs) {
        if (!line.starts_with(verb) || line.size() == verb.size() || line[verb.size()] != ' ') continue;
        std::string_view target = TrimSpace(line.substr(verb.size()));
        if (!IsReloadTarget(target)) return std::nullopt;
        return ReloadRequest{action, std::string(target)};
    }
    return std::nullopt;
}

std::string_view CompleteLines(std::string_view text) {
    size_t end = text.rfind('\n');
    return end == std::string_view::npos ? std::string_view() : text.substr(0, end + 1);
}

}  // namespace

bool IsReloadTarget(std::string_view target) {
    if (target.starts_with(kAppHostPrefix)) target.remove_prefix(kAppHostPrefix.size());
    return IsElementId(target);
}

std::string ReloadLine(const ReloadRequest& request) {
    for (const auto& [verb, action] : kVerbs) {
        if (action == request.action) return std::string(verb) + " " + request.target;
    }
    return std::string(kRescan);
}

bool AppendReloadRequests(const std::filesystem::path& kit, const std::vector<std::string>& lines, std::string& error) {
    const std::filesystem::path file = kit / kReloadFile;
    std::string text;
    for (const std::string& line : lines) text += line + "\n";

    std::error_code ec;
    std::uintmax_t size = std::filesystem::file_size(file, ec);
    if (ec || size > kReloadFileLimit) return WriteTextFile(file, text, error);

    // One write per call, so the kernel sees whole lines; a line it reads half-written waits for its newline.
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out << text;
    out.flush();
    if (!out) {
        error = "cannot write: " + PathToUtf8(file);
        return false;
    }
    return true;
}

std::vector<ReloadRequest> ParseReloadRequests(std::string_view text) {
    std::vector<ReloadRequest> requests;
    text = CompleteLines(text);
    while (!text.empty()) {
        size_t end = text.find('\n');
        std::optional<ReloadRequest> request = ParseLine(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        if (!request || std::find(requests.begin(), requests.end(), *request) != requests.end()) continue;
        requests.push_back(std::move(*request));
    }
    return requests;
}

std::vector<ReloadRequest> ReloadWatcher::Requests(const std::string& text) {
    std::string_view complete = CompleteLines(text);
    if (!m_consumed) {
        m_consumed = std::string(complete);
        return {};
    }
    if (complete == *m_consumed) return {};

    std::string_view added = complete;
    if (complete.size() > m_consumed->size() && complete.substr(0, m_consumed->size()) == *m_consumed) {
        added = complete.substr(m_consumed->size());
    }
    std::vector<ReloadRequest> requests = ParseReloadRequests(added);
    m_consumed = std::string(complete);
    return requests;
}

}  // namespace ampify
