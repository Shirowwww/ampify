#include "hap.hpp"

#include <algorithm>

namespace ampify::airplay {

namespace {

constexpr size_t kMaxTlvValue = 255;
constexpr size_t kFrameLength = 1024;
constexpr size_t kTagLength = 16;

}  // namespace

Bytes EncodeTlv(const TlvItems& items) {
    Bytes out;
    for (const auto& [tag, value] : items) {
        size_t at = 0;
        do {
            size_t size = std::min(kMaxTlvValue, value.size() - at);
            out.push_back(static_cast<char>(tag));
            out.push_back(static_cast<char>(size));
            out.append(value, at, size);
            at += size;
        } while (at < value.size());
    }
    return out;
}

std::optional<std::map<uint8_t, Bytes>> DecodeTlv(std::string_view data) {
    std::map<uint8_t, Bytes> out;
    size_t at = 0;
    while (at < data.size()) {
        if (data.size() - at < 2) return std::nullopt;
        uint8_t tag = static_cast<uint8_t>(data[at]);
        size_t size = static_cast<uint8_t>(data[at + 1]);
        if (data.size() - at - 2 < size) return std::nullopt;
        out[tag].append(data.substr(at + 2, size));
        at += 2 + size;
    }
    return out;
}

Bytes HapCipher::Encrypt(std::string_view plain) {
    Bytes out;
    for (size_t at = 0; at < plain.size(); at += kFrameLength) {
        std::string_view frame = plain.substr(at, kFrameLength);
        Bytes length{static_cast<char>(frame.size() & 0xFF), static_cast<char>(frame.size() >> 8)};
        out += length;
        out += Seal(m_outputKey, CounterNonce(m_outputCounter++), length, frame);
    }
    return out;
}

std::optional<Bytes> HapCipher::Decrypt(std::string_view received) {
    m_pending.append(received);
    Bytes out;
    while (m_pending.size() >= 2) {
        size_t size = static_cast<uint8_t>(m_pending[0]) | (static_cast<size_t>(static_cast<uint8_t>(m_pending[1])) << 8);
        if (size > kFrameLength) return std::nullopt;
        if (m_pending.size() < 2 + size + kTagLength) break;
        std::optional<Bytes> plain = Open(m_inputKey, CounterNonce(m_inputCounter++), std::string_view(m_pending).substr(0, 2),
                                          std::string_view(m_pending).substr(2, size + kTagLength));
        if (!plain) return std::nullopt;
        out += *plain;
        m_pending.erase(0, 2 + size + kTagLength);
    }
    return out;
}

}  // namespace ampify::airplay
