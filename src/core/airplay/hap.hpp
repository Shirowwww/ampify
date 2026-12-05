#pragma once

// Two pieces of HAP (HomeKit Accessory Protocol) that AirPlay 2 pairing reuses: TLV8 bodies, and the encrypted
// framing of a connection once the keys are known (pyatv: auth/hap_tlv8.py, auth/hap_session.py).

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "crypto.hpp"

namespace ampify::airplay {

namespace tlv {
inline constexpr uint8_t kMethod = 0x00;
inline constexpr uint8_t kIdentifier = 0x01;
inline constexpr uint8_t kSalt = 0x02;
inline constexpr uint8_t kPublicKey = 0x03;
inline constexpr uint8_t kProof = 0x04;
inline constexpr uint8_t kEncryptedData = 0x05;
inline constexpr uint8_t kState = 0x06;
inline constexpr uint8_t kError = 0x07;
inline constexpr uint8_t kSignature = 0x0A;
inline constexpr uint8_t kFlags = 0x13;
inline constexpr uint8_t kTransientFlag = 0x10;
}  // namespace tlv

using TlvItems = std::vector<std::pair<uint8_t, Bytes>>;

// Values over 255 bytes are split into items of the same tag, which Decode joins back.
Bytes EncodeTlv(const TlvItems& items);
std::optional<std::map<uint8_t, Bytes>> DecodeTlv(std::string_view data);

// Encrypted blocks of at most 1024 bytes: a 2-byte little-endian length (the block's AAD), the cipher text and
// its tag, the nonce counting the blocks of each direction from 0.
class HapCipher {
public:
    HapCipher(Bytes outputKey, Bytes inputKey) : m_outputKey(std::move(outputKey)), m_inputKey(std::move(inputKey)) {}

    Bytes Encrypt(std::string_view plain);
    // Appends the bytes received and returns the plain text of the whole blocks; nothing when a tag is wrong.
    std::optional<Bytes> Decrypt(std::string_view received);

private:
    Bytes m_outputKey;
    Bytes m_inputKey;
    uint64_t m_outputCounter = 0;
    uint64_t m_inputCounter = 0;
    Bytes m_pending;
};

}  // namespace ampify::airplay
