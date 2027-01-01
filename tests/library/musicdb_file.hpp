#pragma once

// Builds a Library.musicdb field by field, at the offsets read from a real library.

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ampify::test::musicdb {

inline constexpr uint32_t kMacEpochToUnix = 2082844800;

inline void Put32(std::string& bytes, size_t at, uint32_t value) {
    for (int i = 0; i < 4; i++) bytes[at + i] = static_cast<char>((value >> (8 * i)) & 0xff);
}

inline void Put64(std::string& bytes, size_t at, uint64_t value) {
    Put32(bytes, at, static_cast<uint32_t>(value));
    Put32(bytes, at + 4, static_cast<uint32_t>(value >> 32));
}

inline std::string Record(const char* tag, size_t headerBytes) {
    std::string record(headerBytes, '\0');
    record.replace(0, 4, tag);
    return record;
}

inline std::string Boma(uint32_t subtype, size_t totalBytes) {
    std::string boma = Record("boma", totalBytes);
    Put32(boma, 4, 0x14);
    Put32(boma, 8, static_cast<uint32_t>(totalBytes));
    Put32(boma, 12, subtype);
    return boma;
}

inline std::string TextBoma(uint32_t subtype, const std::u16string& text) {
    std::string boma = Boma(subtype, 36 + 2 * text.size());
    Put32(boma, 20, 1);
    Put32(boma, 24, static_cast<uint32_t>(2 * text.size()));
    for (size_t i = 0; i < text.size(); i++) {
        boma[36 + 2 * i] = static_cast<char>(text[i] & 0xff);
        boma[37 + 2 * i] = static_cast<char>(text[i] >> 8);
    }
    return boma;
}

inline std::string NumbersBoma(uint32_t dateAdded, uint32_t durationMs, uint64_t catalogId = 0) {
    std::string boma = Boma(0x1, 384);
    Put32(boma, 112, dateAdded);
    Put32(boma, 176, durationMs);
    Put64(boma, 360, catalogId);
    return boma;
}

inline std::string PlaysBoma(uint64_t id, uint32_t lastPlayed, uint32_t plays, uint32_t skips) {
    std::string boma = Boma(0x17, 72);
    Put64(boma, 20, id);
    Put32(boma, 28, lastPlayed);
    Put32(boma, 32, plays);
    Put32(boma, 36, skips);
    return boma;
}

inline std::string Track(uint64_t id, const std::vector<std::string>& bomas, uint16_t year = 0, uint16_t number = 0,
                  uint64_t album = 0, uint16_t disc = 0) {
    std::string track = Record("itma", 0x178);
    Put32(track, 4, 0x178);
    track[0x54] = static_cast<char>(disc & 0xff);
    track[0x55] = static_cast<char>(disc >> 8);
    track[0xa8] = static_cast<char>(year & 0xff);
    track[0xa9] = static_cast<char>(year >> 8);
    track[0xa0] = static_cast<char>(number & 0xff);
    track[0xa1] = static_cast<char>(number >> 8);
    Put64(track, 0xac, album);
    Put32(track, 12, static_cast<uint32_t>(bomas.size()));
    Put64(track, 16, id);
    for (const std::string& boma : bomas) track += boma;
    Put32(track, 8, static_cast<uint32_t>(track.size()));
    return track;
}

inline std::string Section(uint32_t type, const std::string& content) {
    std::string section = Record("hsma", 0x38);
    Put32(section, 4, 0x38);
    Put32(section, 12, type);
    Put32(section, 16, static_cast<uint32_t>(0x38 + content.size()));
    return section + content;
}

inline std::string TrackList(const std::vector<std::string>& tracks, uint32_t count) {
    std::string list = Record("ltma", 0x5c);
    Put32(list, 4, 0x5c);
    Put32(list, 8, count);
    for (const std::string& track : tracks) list += track;
    return list;
}

// kind: 0 for a playlist of the user's, a number of Apple's for its own lists.
inline std::string Playlist(uint64_t id, const std::vector<std::string>& bomas, char kind = 0) {
    std::string playlist = Record("lpma", 0x170);
    Put32(playlist, 4, 0x170);
    Put32(playlist, 12, static_cast<uint32_t>(bomas.size()));
    Put64(playlist, 0x1e, id);
    playlist[0x4f] = kind;
    for (const std::string& boma : bomas) playlist += boma;
    Put32(playlist, 8, static_cast<uint32_t>(playlist.size()));
    return playlist;
}

inline std::string EntryBoma(uint64_t entry, uint64_t track) {
    std::string boma = Boma(0xDA, 64);
    Put64(boma, 28, entry);
    Put64(boma, 36, track);
    return boma;
}

inline std::string PlaylistList(const std::vector<std::string>& playlists) {
    std::string list = Record("lPma", 0x5c);
    Put32(list, 4, 0x5c);
    Put32(list, 8, static_cast<uint32_t>(playlists.size()));
    for (const std::string& playlist : playlists) list += playlist;
    return list;
}

// A zlib stream of stored blocks: valid input for the decoder without a compressor.
inline std::string ZlibStored(const std::string& data) {
    std::string out("\x78\x01", 2);
    size_t at = 0;
    do {
        size_t length = std::min<size_t>(data.size() - at, 65535);
        bool last = at + length == data.size();
        out.push_back(last ? 1 : 0);
        out.push_back(static_cast<char>(length & 0xff));
        out.push_back(static_cast<char>(length >> 8));
        out.push_back(static_cast<char>(~length & 0xff));
        out.push_back(static_cast<char>((~length >> 8) & 0xff));
        out += data.substr(at, length);
        at += length;
    } while (at < data.size());
    uint32_t a = 1, b = 0;
    for (unsigned char c : data) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>(((b << 16 | a) >> shift) & 0xff));
    return out;
}

inline std::string Envelope(const std::string& payload, uint32_t cryptBytes) {
    std::string file = Record("hfma", 0xa0);
    Put32(file, 4, 0xa0);
    file.replace(0x10, 9, "1.7.0.155");
    file.replace(0x30, 8, std::string("\x1c\xe4\xdc\xf2\xa3\xb9\x4f\xf7", 8));  // the id of the library
    Put32(file, 0x54, cryptBytes);
    file += payload;
    Put32(file, 8, static_cast<uint32_t>(file.size()));
    return file;
}

}  // namespace ampify::test::musicdb
