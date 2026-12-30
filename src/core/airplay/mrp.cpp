#include "mrp.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../base/json.hpp"
#include "plist.hpp"

namespace ampify::airplay {

namespace {

constexpr size_t kHeaderSize = 32;
constexpr size_t kMaxFrame = 8 * 1024 * 1024;
constexpr double kCocoaEpochUnix = 978307200.0;

// ProtocolMessage types and the extension field that holds each one's inner message (protobuf/*.proto).
constexpr int kSetStateType = 4, kSetStateField = 9;
constexpr int kDeviceInfoType = 15, kDeviceInfoUpdateType = 37, kDeviceInfoField = 20;
constexpr int kClientUpdatesType = 16, kClientUpdatesField = 21;
constexpr int kKeyboardSessionType = 24;
constexpr int kConnectionStateType = 38, kConnectionStateField = 42;
constexpr int kSendCommandType = 1, kSendCommandField = 6;
constexpr int kSetVolumeType = 51, kSetVolumeField = 55;
constexpr int kVolumeDidChangeType = 52, kVolumeDidChangeField = 56;
constexpr int kUpdateContentType = 56, kUpdateContentField = 60;
constexpr int kUniqueIdentifierField = 85;

class ProtoWriter {
public:
    void Varint(uint32_t field, uint64_t value) { Key(field, 0); Raw(value); }
    void Bool(uint32_t field, bool value) { Varint(field, value ? 1 : 0); }
    void Text(uint32_t field, std::string_view value) {
        Key(field, 2);
        Raw(value.size());
        m_out.append(value);
    }
    void Float(uint32_t field, float value) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        Key(field, 5);
        for (int i = 0; i < 4; ++i) m_out.push_back(static_cast<char>((bits >> (8 * i)) & 0xFF));
    }
    Bytes Take() { return std::move(m_out); }
    void Raw(uint64_t value) {
        while (value >= 0x80) {
            m_out.push_back(static_cast<char>((value & 0x7F) | 0x80));
            value >>= 7;
        }
        m_out.push_back(static_cast<char>(value));
    }

private:
    void Key(uint32_t field, uint32_t wire) { Raw((static_cast<uint64_t>(field) << 3) | wire); }
    Bytes m_out;
};

struct Field {
    uint32_t number = 0;
    uint64_t value = 0;      // varint, or the bits of a fixed 32 or 64
    std::string_view bytes;  // length-delimited
};

bool ReadVarint(std::string_view data, size_t& at, uint64_t& value) {
    value = 0;
    for (int shift = 0; shift < 64 && at < data.size(); shift += 7) {
        uint8_t byte = static_cast<uint8_t>(data[at++]);
        value |= static_cast<uint64_t>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) return true;
    }
    return false;
}

uint64_t ReadLittle(std::string_view data, size_t at, int size) {
    uint64_t value = 0;
    for (int i = size - 1; i >= 0; --i) value = (value << 8) | static_cast<uint8_t>(data[at + i]);
    return value;
}

// Calls fn(field) for each field of a message; false when the bytes are not a well-formed message.
template <typename Fn>
bool EachField(std::string_view data, Fn&& fn) {
    size_t at = 0;
    while (at < data.size()) {
        uint64_t key = 0;
        if (!ReadVarint(data, at, key)) return false;
        Field field;
        field.number = static_cast<uint32_t>(key >> 3);
        switch (key & 7) {
            case 0: if (!ReadVarint(data, at, field.value)) return false; break;
            case 1: if (data.size() - at < 8) return false; field.value = ReadLittle(data, at, 8); at += 8; break;
            case 5: if (data.size() - at < 4) return false; field.value = ReadLittle(data, at, 4); at += 4; break;
            case 2: {
                uint64_t size = 0;
                if (!ReadVarint(data, at, size) || size > data.size() - at) return false;
                field.bytes = data.substr(at, static_cast<size_t>(size));
                at += static_cast<size_t>(size);
                break;
            }
            default: return false;
        }
        fn(field);
    }
    return true;
}

double AsDouble(uint64_t bits) {
    double value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

double AsFloat(uint64_t bits) {
    uint32_t narrow = static_cast<uint32_t>(bits);
    float value = 0;
    std::memcpy(&value, &narrow, sizeof(value));
    return value;
}

// ProtocolMessage: type, identifier, errorCode 0 (pyatv sets it), the inner message, uniqueIdentifier.
Bytes Envelope(int type, int field, const Bytes& inner, const std::string& identifier, const std::string& uuid) {
    ProtoWriter out;
    out.Varint(1, static_cast<uint64_t>(type));
    if (!identifier.empty()) out.Text(2, identifier);
    out.Varint(4, 0);
    if (field > 0) out.Text(static_cast<uint32_t>(field), inner);
    out.Text(kUniqueIdentifierField, uuid);
    return out.Take();
}

}  // namespace

Bytes EncodeDataFrame(const DataFrame& frame) {
    Bytes out;
    uint64_t size = kHeaderSize + frame.payload.size();
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>((size >> shift) & 0xFF));
    Bytes type = frame.type.substr(0, 12);
    type.resize(12, '\0');
    Bytes command = frame.command.substr(0, 4);
    command.resize(4, '\0');
    out += type + command;
    for (int shift = 56; shift >= 0; shift -= 8) out.push_back(static_cast<char>((frame.seqno >> shift) & 0xFF));
    out.append(4, '\0');
    return out + frame.payload;
}

std::optional<DataFrame> TakeDataFrame(Bytes& buffer, bool* broken) {
    *broken = false;
    if (buffer.size() < kHeaderSize) return std::nullopt;
    uint64_t size = 0;
    for (int i = 0; i < 4; ++i) size = (size << 8) | static_cast<uint8_t>(buffer[i]);
    if (size < kHeaderSize || size > kMaxFrame) {
        *broken = true;
        return std::nullopt;
    }
    if (buffer.size() < size) return std::nullopt;
    DataFrame frame;
    frame.type = buffer.substr(4, 12).c_str();
    frame.command = buffer.substr(16, 4).c_str();
    for (int i = 0; i < 8; ++i) frame.seqno = (frame.seqno << 8) | static_cast<uint8_t>(buffer[20 + i]);
    frame.payload = buffer.substr(kHeaderSize, size - kHeaderSize);
    buffer.erase(0, size);
    return frame;
}

Bytes WrapMessage(std::string_view message) {
    ProtoWriter length;
    length.Raw(message.size());
    Plist data = Plist::Data(length.Take() + Bytes(message));
    return EncodePlist(Plist::Dict({{"params", Plist::Dict({{"data", std::move(data)}})}}));
}

std::vector<Bytes> UnwrapMessages(std::string_view payload) {
    std::vector<Bytes> out;
    std::optional<Plist> root = DecodePlist(payload);
    const Plist* params = root ? root->Find("params") : nullptr;
    const Plist* data = params ? params->Find("data") : nullptr;
    if (!data || data->type != Plist::Type::Data) return out;
    std::string_view rest = data->bytes;
    while (!rest.empty()) {
        // A message starts with its type field (0x08); one that does not is length-prefixed. pyatv relies on the
        // same rule: ConfigureConnectionMessage arrives without the prefix.
        if (static_cast<uint8_t>(rest[0]) == 0x08) {
            out.emplace_back(rest);
            break;
        }
        size_t at = 0;
        uint64_t size = 0;
        if (!ReadVarint(rest, at, size) || size > rest.size() - at) break;
        out.emplace_back(rest.substr(at, static_cast<size_t>(size)));
        rest.remove_prefix(at + static_cast<size_t>(size));
    }
    return out;
}

std::string NewUuid(const RandomSource& random) {
    Bytes bytes = random(16);
    bytes.resize(16, '\0');
    bytes[6] = static_cast<char>((bytes[6] & 0x0F) | 0x40);
    bytes[8] = static_cast<char>((bytes[8] & 0x3F) | 0x80);
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out.push_back('-');
        out.push_back(kHex[static_cast<uint8_t>(bytes[i]) >> 4]);
        out.push_back(kHex[static_cast<uint8_t>(bytes[i]) & 0x0F]);
    }
    return out;
}

namespace mrp {

// The fields pyatv's messages.device_information sets, in the same values.
Bytes DeviceInfo(const std::string& name, const std::string& pairingId, const std::string& identifier,
                 const std::string& uuid) {
    ProtoWriter info;
    info.Text(1, pairingId);
    info.Text(2, name);
    info.Text(3, "iPhone");
    info.Text(4, "18G82");
    info.Text(5, "com.apple.TVRemote");
    info.Text(6, "344.28");
    info.Varint(7, 1);
    info.Varint(8, 108);
    info.Bool(9, true);
    info.Bool(10, true);
    info.Text(12, "com.apple.TVMusic");
    info.Bool(13, true);
    info.Bool(14, true);
    info.Bool(15, true);
    info.Varint(17, 2);
    info.Varint(21, 1);  // DeviceClass iPhone
    info.Varint(22, 1);
    return Envelope(kDeviceInfoType, kDeviceInfoField, info.Take(), identifier, uuid);
}

Bytes SetConnectionState(const std::string& uuid) {
    ProtoWriter inner;
    inner.Varint(1, 2);  // Connected
    return Envelope(kConnectionStateType, kConnectionStateField, inner.Take(), "", uuid);
}

Bytes ClientUpdatesConfig(const std::string& identifier, const std::string& uuid) {
    ProtoWriter inner;
    inner.Bool(1, true);   // artworkUpdates
    inner.Bool(2, false);  // nowPlayingUpdates: pyatv leaves it off, SET_STATE comes anyway
    inner.Bool(3, true);   // volumeUpdates
    inner.Bool(4, true);   // keyboardUpdates
    inner.Bool(5, true);   // outputDeviceUpdates
    return Envelope(kClientUpdatesType, kClientUpdatesField, inner.Take(), identifier, uuid);
}

Bytes GetKeyboardSession(const std::string& identifier, const std::string& uuid) {
    return Envelope(kKeyboardSessionType, 0, {}, identifier, uuid);
}

Bytes SendCommand(Command command, const std::string& identifier, const std::string& uuid) {
    ProtoWriter inner;
    inner.Varint(1, static_cast<uint64_t>(command));
    return Envelope(kSendCommandType, kSendCommandField, inner.Take(), identifier, uuid);
}

Bytes SetVolume(const std::string& deviceUid, float volume, const std::string& uuid) {
    ProtoWriter inner;
    inner.Float(1, volume);
    inner.Text(2, deviceUid);
    return Envelope(kSetVolumeType, kSetVolumeField, inner.Take(), "", uuid);
}

}  // namespace mrp

std::string StateName(const NowPlaying& now) {
    switch (now.playbackState) {
        case 1: return "playing";
        case 2: return now.title.empty() ? "idle" : "paused";
        case 3: return "stopped";
        case 4: return "loading";
        case 5: return "seeking";
        default: return "idle";
    }
}

// JSON has no number for the endless length of a live stream, nor for one a device got wrong: 0, as for an unknown one.
static Json Milliseconds(double seconds) {
    const double ms = std::round(seconds * 1000);
    return Json(std::isfinite(ms) && ms > 0 ? ms : 0.0);
}

std::string NowPlayingJson(const NowPlaying& now, double nowUnixSeconds) {
    double position = now.elapsedSeconds;
    if (now.playbackState == 1 && now.elapsedAtCocoa > 0 && now.rate != 0) {
        position += nowUnixSeconds - kCocoaEpochUnix - now.elapsedAtCocoa;
    }
    if (now.durationSeconds > 0 && position > now.durationSeconds) position = now.durationSeconds;
    Json out(Json::Object{});
    out.Set("title", Json(now.title));
    out.Set("artist", Json(now.artist));
    out.Set("album", Json(now.album));
    out.Set("state", Json(StateName(now)));
    out.Set("positionMs", Milliseconds(position));
    out.Set("durationMs", Milliseconds(now.durationSeconds));
    out.Set("volume", std::isfinite(now.volume) && now.volume >= 0 ? Json(std::round(now.volume * 100)) : Json());
    return out.Dump();
}

unsigned MrpState::Handle(std::string_view message, std::string* identifier) {
    uint64_t type = 0;
    std::string_view inner[128] = {};
    std::string id;
    bool ok = EachField(message, [&](const Field& field) {
        if (field.number == 1) type = field.value;
        if (field.number == 2) id = std::string(field.bytes);
        if (field.number < 128) inner[field.number] = field.bytes;
    });
    if (identifier) *identifier = id;
    if (!ok) return kNone;
    switch (type) {
        case kSetStateType: return HandleSetState(inner[kSetStateField]);
        case kUpdateContentType: return HandleContentUpdate(inner[kUpdateContentField]);
        case kDeviceInfoType:
        case kDeviceInfoUpdateType: {
            std::string deviceUid, clusterId;
            EachField(inner[kDeviceInfoField], [&](const Field& field) {
                if (field.number == 19) deviceUid = std::string(field.bytes);
                if (field.number == 35) clusterId = std::string(field.bytes);
            });
            if (!clusterId.empty() || !deviceUid.empty()) m_deviceUid = clusterId.empty() ? deviceUid : clusterId;
            return kDeviceInfo;
        }
        case kVolumeDidChangeType: {
            double volume = -1;
            std::string device;
            EachField(inner[kVolumeDidChangeField], [&](const Field& field) {
                if (field.number == 1) volume = AsFloat(field.value);
                if (field.number == 3) device = std::string(field.bytes);
            });
            if (!std::isfinite(volume) || volume < 0 || (!m_deviceUid.empty() && device != m_deviceUid)) return kNone;
            m_now.volume = volume;
            return kVolume;
        }
        default: return kNone;
    }
}

// shortcut: one queue for the whole device, as if every SET_STATE came from the active player; pyatv tracks clients
// and players (player_state.py). Move to that if a device mixes the states of several apps.
unsigned MrpState::HandleSetState(std::string_view inner) {
    EachField(inner, [&](const Field& field) {
        if (field.number == 6) m_now.playbackState = static_cast<int>(field.value);
        if (field.number != 3) return;
        m_items.clear();
        m_location = 0;
        EachField(field.bytes, [&](const Field& queue) {
            if (queue.number == 1) m_location = static_cast<size_t>(queue.value);
            if (queue.number != 2) return;
            Item item;
            EachField(queue.bytes, [&](const Field& content) {
                if (content.number == 1) item.identifier = std::string(content.bytes);
                if (content.number == 2) item.metadata += std::string(content.bytes);
            });
            m_items.push_back(std::move(item));
        });
    });
    Refresh();
    return kNowPlaying;
}

unsigned MrpState::HandleContentUpdate(std::string_view inner) {
    EachField(inner, [&](const Field& field) {
        if (field.number != 1) return;
        std::string id;
        Bytes metadata;
        EachField(field.bytes, [&](const Field& content) {
            if (content.number == 1) id = std::string(content.bytes);
            if (content.number == 2) metadata += std::string(content.bytes);
        });
        for (Item& item : m_items) {
            if (item.identifier == id) item.metadata += metadata;  // protobuf: appended fields merge, the last wins
        }
    });
    Refresh();
    return kNowPlaying;
}

void MrpState::Refresh() {
    NowPlaying next;
    next.playbackState = m_now.playbackState;
    next.volume = m_now.volume;
    if (m_location < m_items.size()) {
        EachField(m_items[m_location].metadata, [&](const Field& field) {
            switch (field.number) {
                case 1: next.title = std::string(field.bytes); break;
                case 6: next.album = std::string(field.bytes); break;
                case 7: next.artist = std::string(field.bytes); break;
                case 14: next.durationSeconds = AsDouble(field.value); break;
                case 35: next.elapsedSeconds = AsDouble(field.value); break;
                case 39: next.rate = AsFloat(field.value); break;
                case 74: next.elapsedAtCocoa = AsDouble(field.value); break;
                default: break;
            }
        });
    }
    m_now = next;
}

}  // namespace ampify::airplay
