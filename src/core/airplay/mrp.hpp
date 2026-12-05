#pragma once

// MRP (Media Remote Protocol) over AirPlay 2's data channel, as pyatv does it (protocols/airplay/channels.py,
// protocols/mrp/messages.py and protobuf/*.proto): the 32-byte frame header, the binary plist around the protobuf
// messages, the few messages a remote sends, and the now-playing state read from what the device sends back.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "crypto.hpp"

namespace ampify::airplay {

// One frame: size (4, big-endian, header included), type (12, "sync" or "rply" padded with zeros), command (4,
// "comm" or zeros), sequence number (8), padding (4), then the payload.
struct DataFrame {
    std::string type;     // "sync" or "rply", zeros removed
    std::string command;  // "comm" or empty
    uint64_t seqno = 0;
    Bytes payload;
};

Bytes EncodeDataFrame(const DataFrame& frame);
// Takes one whole frame from the front of `buffer`; `broken` when its size can never be right.
std::optional<DataFrame> TakeDataFrame(Bytes& buffer, bool* broken);

// The payload of a frame that carries one MRP message: {"params": {"data": <varint length><message>}}.
Bytes WrapMessage(std::string_view message);
// The MRP messages of a payload; empty when it holds none.
std::vector<Bytes> UnwrapMessages(std::string_view payload);

// An uppercase random UUID, as pyatv's identifiers.
std::string NewUuid(const RandomSource& random);

namespace mrp {

enum Command : int { kPlay = 1, kPause = 2, kTogglePlayPause = 3, kNextTrack = 5, kPreviousTrack = 6 };

// `identifier` asks the device to answer with the same one; empty for a message that wants no answer.
Bytes DeviceInfo(const std::string& name, const std::string& pairingId, const std::string& identifier,
                 const std::string& uuid);
Bytes SetConnectionState(const std::string& uuid);
Bytes ClientUpdatesConfig(const std::string& identifier, const std::string& uuid);
Bytes GetKeyboardSession(const std::string& identifier, const std::string& uuid);
Bytes SendCommand(Command command, const std::string& identifier, const std::string& uuid);
Bytes SetVolume(const std::string& deviceUid, float volume, const std::string& uuid);

}  // namespace mrp

struct NowPlaying {
    std::string title;
    std::string artist;
    std::string album;
    double durationSeconds = 0;
    double elapsedSeconds = 0;
    double elapsedAtCocoa = 0;  // seconds since 2001-01-01 when elapsedSeconds was true; 0 when unknown
    double rate = 0;
    int playbackState = 0;  // MRP PlaybackState: 1 playing, 2 paused, 3 stopped, 4 interrupted, 5 seeking
    double volume = -1;     // 0 to 1; -1 until the device says
};

// "playing", "paused", "stopped", "loading", "seeking" or "idle", as pyatv's DeviceState reads it.
std::string StateName(const NowPlaying& now);
// The JSON object Ampify.airplay gives: { title, artist, album, state, positionMs, durationMs, volume }.
std::string NowPlayingJson(const NowPlaying& now, double nowUnixSeconds);

// What the device sends on the data channel, folded into one now-playing state.
class MrpState {
public:
    enum Change : unsigned { kNone = 0, kDeviceInfo = 1, kNowPlaying = 2, kVolume = 4 };

    // One serialized ProtocolMessage. Returns what changed; `identifier` gets the message's identifier.
    unsigned Handle(std::string_view message, std::string* identifier = nullptr);

    const NowPlaying& now() const { return m_now; }
    // The output device the volume applies to: clusterID, else deviceUID, from DEVICE_INFO.
    const std::string& deviceUid() const { return m_deviceUid; }

private:
    struct Item {
        std::string identifier;
        Bytes metadata;  // ContentItemMetadata, the fields of later updates appended (the last one wins)
    };

    unsigned HandleSetState(std::string_view inner);
    unsigned HandleContentUpdate(std::string_view inner);
    void Refresh();

    NowPlaying m_now;
    std::vector<Item> m_items;
    size_t m_location = 0;
    std::string m_deviceUid;
};

}  // namespace ampify::airplay
