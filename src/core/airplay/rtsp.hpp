#pragma once

// The HTTP/1.1 and RTSP/1.0 text messages AirPlay exchanges on its control and event connections, written as pyatv
// writes them (support/http.py, support/rtsp.py): no Host header, Content-Length only when there is a body.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crypto.hpp"

namespace ampify::airplay {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct HttpMessage {
    std::string firstLine;  // "RTSP/1.0 200 OK", or "POST /command RTSP/1.0" for a request
    Headers headers;
    Bytes body;

    // The value of a header, matched without case; empty when missing.
    std::string Header(std::string_view name) const;
    // The code of a response line, 0 for a request or a broken line.
    int Status() const;
};

// "<method> <uri> <protocol>", then User-Agent when `userAgent` is set, Content-Length when `body` is not empty, then
// `headers` in their order.
Bytes FormatRequest(std::string_view method, std::string_view uri, std::string_view protocol,
                    std::string_view userAgent, const Headers& headers, std::string_view body = {});
Bytes FormatResponse(std::string_view protocol, int code, std::string_view reason, const Headers& headers);

// Takes one whole message from the front of `buffer`. Nothing while it is incomplete; `broken` is set when the bytes
// can never make a message (a head over 16 KB, a bad Content-Length).
std::optional<HttpMessage> TakeMessage(Bytes& buffer, bool* broken);

}  // namespace ampify::airplay
