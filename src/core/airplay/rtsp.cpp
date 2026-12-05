#include "rtsp.hpp"

#include <cctype>
#include <charconv>

namespace ampify::airplay {

namespace {

constexpr size_t kMaxHead = 16 * 1024;
constexpr size_t kMaxBody = 8 * 1024 * 1024;

bool SameText(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

std::string_view Trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
    return text;
}

}  // namespace

std::string HttpMessage::Header(std::string_view name) const {
    for (const auto& [key, value] : headers) {
        if (SameText(key, name)) return value;
    }
    return {};
}

int HttpMessage::Status() const {
    size_t space = firstLine.find(' ');
    if (firstLine.rfind("RTSP/", 0) != 0 && firstLine.rfind("HTTP/", 0) != 0) return 0;
    if (space == std::string::npos) return 0;
    int code = 0;
    const char* start = firstLine.data() + space + 1;
    std::from_chars(start, firstLine.data() + firstLine.size(), code);
    return code;
}

Bytes FormatRequest(std::string_view method, std::string_view uri, std::string_view protocol,
                    std::string_view userAgent, const Headers& headers, std::string_view body) {
    Bytes out;
    out.append(method).append(" ").append(uri).append(" ").append(protocol);
    if (!userAgent.empty()) out.append("\r\nUser-Agent: ").append(userAgent);
    if (!body.empty()) out.append("\r\nContent-Length: ").append(std::to_string(body.size()));
    for (const auto& [key, value] : headers) out.append("\r\n").append(key).append(": ").append(value);
    out.append("\r\n\r\n").append(body);
    return out;
}

Bytes FormatResponse(std::string_view protocol, int code, std::string_view reason, const Headers& headers) {
    Bytes out;
    out.append(protocol).append(" ").append(std::to_string(code)).append(" ").append(reason).append("\r\n");
    for (const auto& [key, value] : headers) out.append(key).append(": ").append(value).append("\r\n");
    out.append("\r\n");
    return out;
}

std::optional<HttpMessage> TakeMessage(Bytes& buffer, bool* broken) {
    *broken = false;
    size_t end = buffer.find("\r\n\r\n");
    if (end == Bytes::npos) {
        *broken = buffer.size() > kMaxHead;
        return std::nullopt;
    }
    HttpMessage message;
    std::string_view head(buffer.data(), end);
    size_t lineEnd = head.find("\r\n");
    message.firstLine = std::string(head.substr(0, lineEnd));
    while (lineEnd != std::string_view::npos) {
        head.remove_prefix(lineEnd + 2);
        lineEnd = head.find("\r\n");
        std::string_view line = head.substr(0, lineEnd);
        size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        message.headers.emplace_back(std::string(Trimmed(line.substr(0, colon))), std::string(Trimmed(line.substr(colon + 1))));
    }
    size_t length = 0;
    std::string declared = message.Header("Content-Length");
    if (!declared.empty()) {
        auto [ptr, error] = std::from_chars(declared.data(), declared.data() + declared.size(), length);
        if (error != std::errc{} || ptr != declared.data() + declared.size() || length > kMaxBody) {
            *broken = true;
            return std::nullopt;
        }
    }
    if (buffer.size() - end - 4 < length) return std::nullopt;
    message.body = buffer.substr(end + 4, length);
    buffer.erase(0, end + 4 + length);
    return message;
}

}  // namespace ampify::airplay
