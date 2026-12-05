#pragma once

// Shared by the AirPlay tests: hexadecimal, the SRP vector made with srptools 1.0.1 (pyatv's SRP library; a = 01..20,
// b = 65..84, PIN 3939), and the MRP messages a device sends, written field by field from pyatv's .proto files.

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace ampify::test::airplay {

inline std::string H(std::string_view hex) {
    std::string out;
    auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1])));
    return out;
}

inline std::string Hex(std::string_view bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (char c : bytes) {
        out.push_back(kDigits[static_cast<uint8_t>(c) >> 4]);
        out.push_back(kDigits[static_cast<uint8_t>(c) & 0x0F]);
    }
    return out;
}

// `value` as `size` big-endian bytes, in hexadecimal.
inline std::string HexOf(uint64_t value, int size) {
    std::string bytes;
    for (int shift = 8 * (size - 1); shift >= 0; shift -= 8) bytes.push_back(static_cast<char>((value >> shift) & 0xFF));
    return Hex(bytes);
}

struct SrpVector {
    std::string a, salt, b, expectedA, k;
};

inline const SrpVector& Vector() {
    static const SrpVector vector{
        H("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20"),
        H("d62c98fe76c77ad445828c33063fc36f"),
        H("53f73af00682bf0e058a56173195caed5236b32c94501e2f67553479b7344e32c935ea8ef93adcb9dd340386b6963498"
          "85d4c239b0b7b98e2877a37faae3397046a30ba78331ff11aacaec523e50ab3ebb3fdde50cbf1438b2b0690c8927aeba"
          "f66d748f398927e1eb60c2ab3e8323976af921a93736befa9509fb87a970693e23494d936711603b704e33e3941f9982"
          "ab7996625fd73bf635afdd1c64e2ad99b69458a9cc887e6e31067fcbb3dc7c7674189d1bf2198dd3edc47a1de3aa7536"
          "7921581e92b3156434c2c290a088c6d03085b2f3714281f2932058658405be1086eca5ed2362365819b30503fc496cbf"
          "297638b58a49593079a9b87d69b0a14ab664c61b01ccdc4201755ed9c18591b38dfab60e83b44ae9fd3dcae3d28cdb20"
          "06e33c4e0a30ce5e493a3b330c3404c6da5ca35226ebeea64907663ce3ae2e5eba7693989e245ad11531dd2715a375e5"
          "51939b7b3dacf758f4a56da797641cbc5f8c9d0ff82461ad1c8cbbd35a0dba53a8d27cbc743f94c23696aa67d6cc2de1"),
        H("bc0e7cf5dc3babf67dcedbb3b140aacc6cac43f4336b43bbd5de48d6ea7c8eda66924e354255225bccad9debe21182e6"
          "bb050f3ff3e6cfbb62c229379968c70ca436ad649a0b051373184215eef046f6f1f2256838f958581f6c7b2b85fa4afe"
          "326a0e8a951d4489305331aff88a136fd8d108bcc95fceb7e557c889c828bd23fb0702f053e1ca6470fb3c76bce4843f"
          "c005c7ea675740f8550212656cfc8919d9db805a434a68229e0d9dfe43fc16dc680a5ce74b77cf374353b05759bc1da3"
          "a9dabde30a4209381c87ca83d9483abdf66b86f9b1cbda9ad82c62712b87ce6fb7069b8fc8df344261821a06d0dc5106"
          "af76d4245f3f7737a94dbc484b415555dc401842d3011204553ba9f611b02bc38de26eba1a76bf8350205a62c436ba1c"
          "3c7c69d59318bd107fd1c1f5d846b3142e85a5d49e522655e020ed1bfe1e186cf923bf328f0b9b4c6a8aa3266ed9125b"
          "b98d63827110713be7803122ee4603c54ea31863ce4b10aff31f9073cf63b94733b4f066e72d4ec35687047d5d0db160"),
        H("9eabb87bb9e1fad6d2190b75ae0ad3f47d4aa64c649be528ad9ec2284d3a7b3c7bc2b2722a2b00290c8a4e49b3e2dc97"
          "12fe2389284e269c3448b2065cff8839"),
    };
    return vector;
}

// A protobuf message written field by field.
class Proto {
public:
    Proto& Varint(uint32_t field, uint64_t value) { Key(field, 0); Raw(value); return *this; }
    Proto& Text(uint32_t field, std::string_view value) {
        Key(field, 2);
        Raw(value.size());
        m_out.append(value);
        return *this;
    }
    Proto& Double(uint32_t field, double value) { return Fixed(field, 1, &value, 8); }
    Proto& Float(uint32_t field, float value) { return Fixed(field, 5, &value, 4); }
    const std::string& bytes() const { return m_out; }

private:
    Proto& Fixed(uint32_t field, uint32_t wire, const void* value, size_t size) {
        Key(field, wire);
        uint64_t bits = 0;
        std::memcpy(&bits, value, size);
        for (size_t i = 0; i < size; ++i) m_out.push_back(static_cast<char>((bits >> (8 * i)) & 0xFF));
        return *this;
    }
    void Key(uint32_t field, uint32_t wire) { Raw((static_cast<uint64_t>(field) << 3) | wire); }
    void Raw(uint64_t value) {
        while (value >= 0x80) {
            m_out.push_back(static_cast<char>((value & 0x7F) | 0x80));
            value >>= 7;
        }
        m_out.push_back(static_cast<char>(value));
    }
    std::string m_out;
};

// DEVICE_INFO_MESSAGE (15), its inner message in field 20: deviceUID 19, clusterID 35.
inline std::string DeviceInfoReply(std::string_view identifier, std::string_view uid, std::string_view cluster) {
    Proto info;
    info.Text(2, "HomePod").Text(19, uid);
    if (!cluster.empty()) info.Text(35, cluster);
    return Proto().Varint(1, 15).Text(2, identifier).Text(20, info.bytes()).bytes();
}

// SET_STATE_MESSAGE (4), field 9: playbackQueue 3 { location 1, contentItems 2 { identifier 1, metadata 2 } },
// playbackState 6. Metadata: title 1, albumName 6, trackArtistName 7, duration 14, elapsedTime 35.
inline std::string SetState(std::string_view title, std::string_view artist, std::string_view album, double duration,
                            int playbackState) {
    Proto metadata;
    metadata.Text(1, title).Text(6, album).Text(7, artist).Double(14, duration).Double(35, 10.0);
    Proto item;
    item.Text(1, "item-1").Text(2, metadata.bytes());
    Proto queue;
    queue.Varint(1, 0).Text(2, item.bytes());
    Proto inner;
    inner.Text(3, queue.bytes()).Varint(6, static_cast<uint64_t>(playbackState));
    return Proto().Varint(1, 4).Text(9, inner.bytes()).bytes();
}

// UPDATE_CONTENT_ITEM_MESSAGE (56), field 60: contentItems 1 { identifier 1, metadata 2 { title 1 } }.
inline std::string UpdateTitle(std::string_view itemId, std::string_view title) {
    Proto metadata;
    metadata.Text(1, title);
    Proto item;
    item.Text(1, itemId).Text(2, metadata.bytes());
    Proto inner;
    inner.Text(1, item.bytes());
    return Proto().Varint(1, 56).Text(60, inner.bytes()).bytes();
}

// VOLUME_DID_CHANGE_MESSAGE (52), field 56: volume 1, outputDeviceUID 3.
inline std::string VolumeChange(float volume, std::string_view uid) {
    Proto inner;
    inner.Float(1, volume).Text(3, uid);
    return Proto().Varint(1, 52).Text(56, inner.bytes()).bytes();
}

}  // namespace ampify::test::airplay
