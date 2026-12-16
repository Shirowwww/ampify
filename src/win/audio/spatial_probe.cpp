// The spatial streams (hooks_detail.hpp, "Spatial streams"): numbered as they open, each Apple's or the second
// player's, and when each last passed. With the probe on, what a Dolby Atmos mix rests on goes to the journal: when each
// stream starts to sound and goes quiet, how its objects come and whether they carry metadata items. The audio threads
// only leave events (never waiting on a lock); a thread of its own writes them to the journal.

#include <windows.h>
#include <spatialaudiometadata.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../core/audio/object_pass.hpp"
#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks::detail {

namespace {

constexpr float kAudible = 1e-4f;          // -80 dBFS: under it a block counts as silence
constexpr size_t kMaxEvents = 1024;        // between two writes to the journal; more are dropped
constexpr double kLiveWithin = 0.3;        // seconds since a stream's last pass for it to count as playing
constexpr size_t kStreamSlots = 8;

double SteadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Event {
    double at = 0;
    std::uint64_t stream = 0;
    char what = 0;  // spatial: F first pass, A audible, Q quiet; stereo: f, a, q
    std::uint32_t objects = 0;
    std::uint32_t available = 0;
};

struct SpatialStream {
    std::atomic<const void*> stream{nullptr};
    std::atomic<std::uint64_t> number{0};
    std::atomic<bool> ghost{false};
    std::atomic<bool> objectNoted{false};
    std::atomic<bool> items{false};             // its objects were activated for metadata items
    std::atomic<std::uint64_t> passes{0};
    std::atomic<std::uint64_t> reported{0};     // passes at the last report
    std::atomic<std::uint32_t> objects{0};
    std::atomic<std::uint32_t> available{0};
    std::atomic<float> peak{0};                 // since the last report
    std::atomic<std::uint64_t> itemCount{0};    // metadata items its objects carried, since the last report
    std::atomic<std::uint64_t> itemObjects{0};  // object passes that carried any, since the last report
    std::atomic<double> lastPass{0};
    std::atomic<bool> audible{false};
};

std::array<SpatialStream, kStreamSlots> g_streams;
std::atomic<std::uint64_t> g_streamCount{0};
std::atomic<bool> g_on{false};
std::atomic<bool> g_ghostExpected{false};

std::mutex g_eventsLock;
std::vector<Event> g_events;

void Push(const Event& event) {
    std::unique_lock<std::mutex> lock(g_eventsLock, std::try_to_lock);
    if (!lock.owns_lock() || g_events.size() >= g_events.capacity()) return;
    g_events.push_back(event);  // reserved by SpatialProbe: no allocation here
}

SpatialStream* Find(const void* stream) {
    const std::uint64_t count = g_streamCount.load(std::memory_order_relaxed);
    // The newest first: Windows hands an address out again.
    for (std::uint64_t i = 0; i < std::min<std::uint64_t>(count, kStreamSlots); i++) {
        SpatialStream& slot = g_streams[(count - 1 - i) % kStreamSlots];
        if (slot.stream.load(std::memory_order_relaxed) == stream) return &slot;
    }
    return nullptr;
}

std::string Milliseconds(double seconds) {
    // The steady clock's seconds within the last thousand: enough to tell events of one moment apart.
    return Fixed(std::fmod(seconds, 1000.0) * 1000.0, 1) + " ms";
}

std::string Line(const Event& event) {
    const std::string at = Milliseconds(event.at);
    switch (event.what) {
    case 'F':
        return "probe: " + at + " spatial #" + std::to_string(event.stream) + " first pass, " +
               std::to_string(event.objects) + " object(s), " + std::to_string(event.available) + " dynamic free";
    case 'A': return "probe: " + at + " spatial #" + std::to_string(event.stream) + " sounds";
    case 'Q': return "probe: " + at + " spatial #" + std::to_string(event.stream) + " goes quiet";
    case 'f': return "probe: " + at + " stereo #" + std::to_string(event.stream) + " first block";
    case 'a': return "probe: " + at + " stereo #" + std::to_string(event.stream) + " sounds";
    case 'q': return "probe: " + at + " stereo #" + std::to_string(event.stream) + " goes quiet";
    default: return "probe: " + at + " ?";
    }
}

// Once a second: the events, and how each live spatial stream is fed.
void Report() {
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> lock(g_eventsLock);
        events.assign(g_events.begin(), g_events.end());
        g_events.clear();
    }
    for (const Event& event : events) Note(Line(event));
    const double now = SteadySeconds();
    for (SpatialStream& slot : g_streams) {
        if (!slot.stream.load() || now - slot.lastPass.load() > 2.0) continue;
        const std::uint64_t passes = slot.passes.load();
        const std::uint64_t since = passes - slot.reported.exchange(passes);
        const float peak = slot.peak.exchange(0);
        Note("probe: spatial #" + std::to_string(slot.number.load()) + (slot.ghost.load() ? " (second player)" : "") +
             ": " + std::to_string(since) + " pass(es) in the last second, " + std::to_string(slot.objects.load()) +
             " object(s), " + std::to_string(slot.available.load()) + " dynamic free, peak " +
             (peak > 0 ? Fixed(20.0 * std::log10(peak), 1) + " dBFS" : std::string("silent")) + ", " +
             std::to_string(slot.itemCount.exchange(0)) + " metadata item(s) on " +
             std::to_string(slot.itemObjects.exchange(0)) + " object pass(es)");
    }
}

void StartReporter() {
    static std::once_flag started;
    std::call_once(started, [] {
        std::thread([] {
            while (true) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                if (g_on.load()) Report();
            }
        }).detach();
    });
}

// The metadata items each object of the pass carries (Apple writes them before the pass ends).
void CountItems(SpatialStream& slot, const audio::ObjectBuffer* objects, size_t count) {
    for (size_t o = 0; o < count; o++) {
        auto* object = static_cast<ISpatialAudioObjectForMetadataItems*>(const_cast<void*>(objects[o].key));
        ISpatialAudioMetadataItems* items = nullptr;
        if (FAILED(object->GetSpatialAudioMetadataItems(&items)) || !items) continue;
        UINT16 n = 0;
        if (SUCCEEDED(items->GetItemCount(&n)) && n > 0) {
            slot.itemCount.fetch_add(n, std::memory_order_relaxed);
            slot.itemObjects.fetch_add(1, std::memory_order_relaxed);
        }
        items->Release();
    }
}

// Peak and edges of a pass, for the journal.
void Measure(SpatialStream& slot, const audio::ObjectBuffer* objects, size_t count, unsigned frames,
             unsigned available, double now) {
    float peak = 0;
    for (size_t o = 0; o < count; o++) {
        for (unsigned i = 0; i < frames; i++) peak = std::max(peak, std::fabs(objects[o].samples[i]));
    }
    const std::uint64_t number = slot.number.load(std::memory_order_relaxed);
    if (slot.passes.load(std::memory_order_relaxed) == 1) {
        Push({now, number, 'F', static_cast<std::uint32_t>(count), available});
    }
    slot.available.store(available, std::memory_order_relaxed);
    if (peak > slot.peak.load(std::memory_order_relaxed)) slot.peak.store(peak, std::memory_order_relaxed);
    const bool audible = peak > kAudible;
    if (slot.audible.exchange(audible, std::memory_order_relaxed) != audible || slot.passes.load() == 1) {
        Push({now, number, audible ? 'A' : 'Q'});
    }
    if (slot.items.load(std::memory_order_relaxed)) CountItems(slot, objects, count);
}

}  // namespace

bool SpatialProbeOn() { return g_on.load(); }

void SpatialProbe(bool on) {
    if (on) {
        {
            std::lock_guard<std::mutex> lock(g_eventsLock);
            g_events.reserve(kMaxEvents);
        }
        StartReporter();
    }
    if (g_on.exchange(on) != on) Note(on ? "probe: on" : "probe: off");
}

void ExpectGhostSpatial(bool expected) { g_ghostExpected = expected; }

bool SpatialStreamOpened(const void* stream, bool claimed) {
    const double now = SteadySeconds();
    bool another = false;
    for (const SpatialStream& slot : g_streams) {
        if (slot.stream.load() && !slot.ghost.load() && now - slot.lastPass.load() < kLiveWithin) another = true;
    }
    const bool ghost = claimed || (g_ghostExpected.load() && another);
    const std::uint64_t number = g_streamCount.load() + 1;
    SpatialStream& slot = g_streams[(number - 1) % kStreamSlots];
    slot.stream = nullptr;  // not found while it is set up
    slot.number = number;
    slot.ghost = ghost;
    slot.objectNoted = false;
    slot.items = false;
    slot.passes = 0;
    slot.reported = 0;
    slot.objects = 0;
    slot.available = 0;
    slot.peak = 0;
    slot.itemCount = 0;
    slot.itemObjects = 0;
    slot.lastPass = now;
    slot.audible = false;
    slot.stream = stream;
    g_streamCount = number;
    if (g_on.load() || ghost) {
        Note("probe: " + Milliseconds(now) + " spatial #" + std::to_string(number) + " opened" +
             (ghost ? ", the second player's" : ""));
    }
    return ghost;
}

void SpatialObjectOpened(const void* stream, bool items, int type, long result) {
    SpatialStream* slot = Find(stream);
    if (!slot) return;
    const bool failed = result < 0;
    if (!failed && items) slot->items = true;
    if (!failed && slot->objectNoted.exchange(true)) return;
    if (!g_on.load() && !slot->ghost.load()) return;
    char code[16];
    std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
    Note("probe: spatial #" + std::to_string(slot->number.load()) + (failed ? " refused an object" : " first object") +
         " (" + (items ? "metadata items" : "metadata commands") + ", type " + std::to_string(type) + ", " + code + ")");
}

SpatialRole SpatialPassProbed(const void* stream, const audio::ObjectBuffer* objects, size_t count, unsigned frames,
                              unsigned available) {
    SpatialStream* slot = Find(stream);
    if (!slot) return {};
    const double now = SteadySeconds();
    slot->passes.fetch_add(1, std::memory_order_relaxed);
    slot->objects.store(static_cast<std::uint32_t>(count), std::memory_order_relaxed);
    slot->lastPass.store(now, std::memory_order_relaxed);
    if (g_on.load(std::memory_order_relaxed)) Measure(*slot, objects, count, frames, available, now);
    return {slot->number.load(std::memory_order_relaxed), slot->ghost.load(std::memory_order_relaxed)};
}

int AppleSpatialObjects() {
    const double now = SteadySeconds();
    const std::uint64_t count = g_streamCount.load();
    for (std::uint64_t i = 0; i < std::min<std::uint64_t>(count, kStreamSlots); i++) {
        const SpatialStream& slot = g_streams[(count - 1 - i) % kStreamSlots];
        if (!slot.stream.load() || slot.ghost.load() || now - slot.lastPass.load() > kLiveWithin) continue;
        return static_cast<int>(slot.objects.load());
    }
    return 0;
}

void StereoBlockProbed(std::uint64_t stream, bool audible) {
    if (!g_on.load(std::memory_order_relaxed)) return;
    static std::atomic<std::uint64_t> seen{0};
    static std::atomic<bool> was{false};
    const double now = SteadySeconds();
    if (seen.exchange(stream, std::memory_order_relaxed) != stream) {
        Push({now, stream, 'f'});
        was.store(!audible, std::memory_order_relaxed);
    }
    if (was.exchange(audible, std::memory_order_relaxed) != audible) Push({now, stream, audible ? 'a' : 'q'});
}

}  // namespace ampify::win::audio_hooks::detail
