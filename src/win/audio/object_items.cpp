#include "object_items.hpp"

#include <mmdeviceapi.h>
#include <spatialaudioclient.h>
#include <spatialaudiometadata.h>
#include <winrt/base.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <string>

#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks::detail {

namespace {

// Dolby's own items (measured 22/12/2026): command 9 is the place, three 16-bit numbers from 0 to 32767, left to right,
// front to back and floor to ceiling.
constexpr GUID kDolbyFormat = {0x7A19A1F4, 0x1F20, 0x4255, {0x8D, 0x3E, 0xDA, 0x67, 0xC5, 0x8D, 0x1A, 0x9B}};
constexpr BYTE kDolbyPlace = 9;
constexpr size_t kPlaceBytes = 6;
constexpr double kPlaceMost = 32767.0;
constexpr float kMiddle = 0.70710678f;

// A block of items as kept: per item its frame offset (2 bytes) and command count (1), per command its id, its length
// and its value.
constexpr size_t kItemHead = 3;
constexpr size_t kCommandHead = 2;

struct Tools {
    GUID format{};
    winrt::com_ptr<ISpatialAudioMetadataReader> readers[2];  // by ItemsOf
    winrt::com_ptr<ISpatialAudioMetadataWriter> writer;      // Apple's stream only
};
std::atomic<const Tools*> g_tools{nullptr};  // never freed: an audio thread may hold it

winrt::com_ptr<ISpatialAudioMetadataClient> MetadataClient(const GUID& format) {
    winrt::com_ptr<IMMDeviceEnumerator> devices;
    winrt::com_ptr<IMMDevice> device;
    winrt::com_ptr<ISpatialAudioMetadataClient> client;
    GUID id = format;
    PROPVARIANT asked{};
    asked.vt = VT_CLSID;
    asked.puuid = &id;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.put()))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
        FAILED(device->Activate(__uuidof(ISpatialAudioMetadataClient), CLSCTX_INPROC_SERVER, &asked,
                                client.put_void()))) {
        return nullptr;
    }
    return client;
}

// The items as bytes, 0 when there are none, they do not fit or a call fails. Of items for the same frame, only the
// last counts: Apple writes two where two of its blocks meet.
size_t ReadItems(ISpatialAudioMetadataReader& reader, ISpatialAudioMetadataItems* items, std::span<std::uint8_t> out) {
    if (FAILED(reader.Open(items))) return 0;
    size_t size = 0, itemStart = 0;
    UINT8 commands = 0;
    UINT16 offset = 0;
    bool whole = true;
    for (int lastOffset = -1; whole && reader.ReadNextItem(&commands, &offset) == S_OK; lastOffset = offset) {
        if (offset == lastOffset) size = itemStart;
        itemStart = size;
        whole = size + kItemHead <= out.size();
        if (!whole) break;
        std::memcpy(out.data() + size, &offset, sizeof(offset));
        out[size + 2] = commands;
        size += kItemHead;
        for (UINT8 c = 0; whole && c < commands; c++) {
            BYTE id = 0;
            UINT32 length = 0;
            const size_t left = out.size() - size;
            whole = left > kCommandHead &&
                    reader.ReadNextItemCommand(&id, out.data() + size + kCommandHead,
                                               static_cast<UINT32>(left - kCommandHead), &length) == S_OK &&
                    length <= 255;
            if (!whole) break;
            out[size] = id;
            out[size + 1] = static_cast<std::uint8_t>(length);
            size += kCommandHead + length;
        }
    }
    reader.Close();
    return whole ? size : 0;
}

void WriteItems(ISpatialAudioMetadataWriter& writer, ISpatialAudioMetadataItems* items,
                std::span<const std::uint8_t> from) {
    if (FAILED(writer.Open(items))) return;
    for (size_t at = 0; at + kItemHead <= from.size();) {
        UINT16 offset = 0;
        std::memcpy(&offset, from.data() + at, sizeof(offset));
        const UINT8 commands = from[at + 2];
        at += kItemHead;
        if (FAILED(writer.WriteNextItem(offset))) break;
        for (UINT8 c = 0; c < commands; c++) {
            const UINT32 length = from[at + 1];
            writer.WriteNextItemCommand(from[at], from.data() + at + kCommandHead, length);
            at += kCommandHead + length;
        }
    }
    writer.Close();
}

// How far right the place in `from` is, 0 to 1; below 0 when it holds none.
double Across(std::span<const std::uint8_t> from) {
    double across = -1;
    for (size_t at = 0; at + kItemHead <= from.size();) {
        const UINT8 commands = from[at + 2];
        at += kItemHead;
        for (UINT8 c = 0; c < commands; c++) {
            const size_t length = from[at + 1];
            if (from[at] == kDolbyPlace && length == kPlaceBytes) {
                std::int16_t x = 0;
                std::memcpy(&x, from.data() + at + kCommandHead, sizeof(x));
                across = std::clamp(x / kPlaceMost, 0.0, 1.0);
            }
            at += kCommandHead + length;
        }
    }
    return across;
}

}  // namespace

void PrepareObjectItems(const GUID& format) {
    if (const Tools* tools = g_tools.load(); tools && tools->format == format) return;
    auto tools = std::make_unique<Tools>();
    tools->format = format;
    const auto client = MetadataClient(format);
    if (!client || FAILED(client->ActivateSpatialAudioMetadataReader(tools->readers[0].put())) ||
        FAILED(client->ActivateSpatialAudioMetadataReader(tools->readers[1].put())) ||
        FAILED(client->ActivateSpatialAudioMetadataWriter(SpatialAudioMetadataWriterOverflow_Fail,
                                                          tools->writer.put()))) {
        Note("Sing: the places of the Dolby Atmos objects cannot be read, the voice is looked for in their plain sum");
        return;
    }
    g_tools.store(tools.release());
}

ObjectItems::ObjectItems(ItemsOf owner, size_t objects)
    : m_owner(owner), m_now(objects), m_sides(objects * 2, kMiddle), m_held(objects) {}

void ObjectItems::Read(void* const* items, size_t objects) {
    const Tools* tools = g_tools.load();
    for (size_t o = 0; o < std::min(objects, m_now.size()); o++) {
        Block& now = m_now[o];
        now.size = 0;
        if (!tools || !items[o]) continue;
        now.size = ReadItems(*tools->readers[static_cast<int>(m_owner)],
                             static_cast<ISpatialAudioMetadataItems*>(items[o]), now.bytes);
        const double across =
            tools->format == kDolbyFormat ? Across({now.bytes.data(), now.size}) : -1;
        if (across < 0) continue;  // where it was
        m_sides[o * 2] = static_cast<float>(std::cos(across * std::numbers::pi / 2));
        m_sides[o * 2 + 1] = static_cast<float>(std::sin(across * std::numbers::pi / 2));
    }
}

void ObjectItems::Hold(std::int64_t frame) {
    for (size_t o = 0; o < m_now.size(); o++) m_held.Take(o, frame, {m_now[o].bytes.data(), m_now[o].size});
}

void ObjectItems::Give(void* const* items, size_t objects, std::int64_t frame) {
    const Tools* tools = g_tools.load();
    if (!tools || m_owner != ItemsOf::Apple) return;
    for (size_t o = 0; o < std::min(objects, m_now.size()); o++) {
        const Block& now = m_now[o];
        if (!items[o] || now.size == 0) continue;
        const std::span<const std::uint8_t> held = m_held.At(o, frame);
        if (held.empty() || std::ranges::equal(held, std::span(now.bytes.data(), now.size))) continue;
        WriteItems(*tools->writer, static_cast<ISpatialAudioMetadataItems*>(items[o]), held);
    }
}

}  // namespace ampify::win::audio_hooks::detail
