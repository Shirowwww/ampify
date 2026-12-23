// Dolby Atmos through the deck (hooks_detail.hpp): a spatial pass hands over one mono buffer per object, the deck takes
// them interleaved, one channel per object in the order the objects first came. The deck's copy of channel c leaves
// through the second player's object c, the very one it came from, so the two streams' objects need not match.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "../../core/audio/object_pass.hpp"
#include "../../core/automix/mix_deck.hpp"
#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks::detail {

namespace {

// Spatial streams are numbered apart from the stereo ones: the deck tells streams apart by their number.
constexpr std::uint64_t kSpatialNumbers = std::uint64_t{1} << 40;
constexpr int kMaxChannels = automix::MixDeck::kMaxChannels;

// One stream's objects as the deck's channels, kept by stream: its passes move between the audio engine's threads
// (16/12/2026), and kept per thread, the second player's gain began again on each move, fading in from -12 dB (the
// deck's copy sank up to 10 dB for two seconds). A stream's passes never overlap: only its own thread of the moment
// touches its layout. Found or claimed under g_layoutLock, so one stream only ever has it; a pass ends by storing its
// number again, which the next pass, on whatever thread, reads first.
struct Layout {
    std::atomic<std::uint64_t> number{0};
    double lastPass = 0;  // under g_layoutLock
    std::array<const void*, kMaxChannels> keys{};
    int channels = 0;
    bool full = false;  // more objects than the deck takes: the stream stays out of it
    std::vector<float> samples;
    std::array<int, audio::ObjectPass::kMaxObjects> channelOf{};  // this pass's objects
    std::array<void*, kMaxChannels> items{};                      // this pass's metadata items, by channel
    std::unique_ptr<audio::ObjectPass> gain;  // the second player's: Apple's gain, with a state of its own
};
constexpr float kSilent = 1e-6f;
constexpr size_t kLayoutSlots = 8;
constexpr double kGoneAfterSeconds = 1.0;  // a stream passes every 10 ms: one quiet that long is gone
std::array<Layout, kLayoutSlots> g_layouts;
std::mutex g_layoutLock;  // a few comparisons, once a pass

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The stream's layout, or the one gone longest taken over for it. None when all are in use: the stream stays out of
// the mix.
Layout* LayoutOf(std::uint64_t number) {
    const double now = Now();
    std::lock_guard<std::mutex> lock(g_layoutLock);
    Layout* spare = nullptr;
    for (Layout& layout : g_layouts) {
        if (layout.number.load(std::memory_order_acquire) == number) {
            layout.lastPass = now;
            return &layout;
        }
        if (now - layout.lastPass >= kGoneAfterSeconds && (!spare || layout.lastPass < spare->lastPass)) {
            spare = &layout;
        }
    }
    if (!spare) return nullptr;
    spare->lastPass = now;
    spare->channels = 0;
    spare->full = false;
    spare->gain.reset();
    spare->number.store(number, std::memory_order_release);
    return spare;
}

void Release(Layout& layout, std::uint64_t number) { layout.number.store(number, std::memory_order_release); }

// The pass's objects interleaved into the layout's samples. False when they do not fit the deck.
bool Gather(Layout& layout, const audio::ObjectBuffer* objects, void* const* items, size_t count, unsigned frames) {
    if (count > layout.channelOf.size()) layout.full = true;
    for (size_t o = 0; o < count && !layout.full; o++) {
        int c = 0;
        while (c < layout.channels && layout.keys[c] != objects[o].key) c++;
        if (c == layout.channels) {
            if (c == kMaxChannels) {
                layout.full = true;
                break;
            }
            layout.keys[c] = objects[o].key;
            layout.channels++;
        }
        layout.channelOf[o] = c;
    }
    if (layout.full) return false;
    const auto width = static_cast<size_t>(layout.channels);
    layout.items.fill(nullptr);
    for (size_t o = 0; o < count; o++) layout.items[layout.channelOf[o]] = items[o];
    layout.samples.assign(frames * width, 0.0f);  // its capacity stays: memory only on the stream's first passes
    for (size_t o = 0; o < count; o++) {
        float* to = layout.samples.data() + layout.channelOf[o];
        for (unsigned i = 0; i < frames; i++) to[i * width] = objects[o].samples[i];
    }
    return true;
}

void Scatter(const Layout& layout, const audio::ObjectBuffer* objects, size_t count, unsigned frames) {
    const auto width = static_cast<size_t>(layout.channels);
    for (size_t o = 0; o < count; o++) {
        const float* from = layout.samples.data() + layout.channelOf[o];
        for (unsigned i = 0; i < frames; i++) objects[o].samples[i] = from[i * width];
    }
}

bool Sounds(const audio::ObjectBuffer* objects, size_t count, unsigned frames) {
    return std::any_of(objects, objects + count, [frames](const audio::ObjectBuffer& object) {
        return std::any_of(object.samples, object.samples + frames, [](float s) { return s > kSilent || s < -kSilent; });
    });
}

}  // namespace

void SpatialMainPass(const SpatialRole& role, const audio::ObjectBuffer* objects, void* const* items, size_t count,
                     unsigned frames, int rate) {
    if (Sounds(objects, count, frames)) SingHearsObjects(role.number, rate);
    const bool mix = AutoMixOpen();
    if ((!mix && !SingHoldsSound()) || role.number == 0 || count == 0) return;
    Layout* layout = LayoutOf(role.number);
    if (!layout) return;
    if (Gather(*layout, objects, items, count, frames)) {
        if (mix) AutoMixMain(layout->samples.data(), frames, rate, kSpatialNumbers + role.number, 0, layout->channels);
        // As on the stereo stream: the leveler and the analysis then see the objects as they are heard.
        SingObjects(role.number, layout->samples.data(), frames, rate, layout->channels, layout->items.data());
        Scatter(*layout, objects, count, frames);
    }
    Release(*layout, role.number);
}

bool SpatialTailPass(const SpatialRole& role, const audio::ObjectBuffer* objects, void* const* items, size_t count,
                     unsigned frames, int rate, double gain) {
    Layout* layout = AutoMixOpen() && role.number != 0 && count > 0 ? LayoutOf(role.number) : nullptr;
    bool heard = false;
    const bool gathered = layout && Gather(*layout, objects, items, count, frames);
    if (gathered) {
        heard = AutoMixTail(layout->samples.data(), frames, rate, false, kSpatialNumbers + role.number, 0,
                            layout->channels);
        heard = SingTailObjects(layout->samples.data(), frames, rate, layout->channels, layout->items.data(), heard);
        if (heard) Scatter(*layout, objects, count, frames);
    }
    if (!heard) {
        for (size_t o = 0; o < count; o++) std::fill_n(objects[o].samples, frames, 0.0f);
    }
    if (!gathered) {
        if (layout) Release(*layout, role.number);
        return false;
    }
    // On silence too: a new pass fades in over its first second and eases up from unity, which, begun only once the
    // deck was heard, sank the take-over by 8 dB for a second (16/12/2026).
    if (!layout->gain) layout->gain = std::make_unique<audio::ObjectPass>(rate);
    layout->gain->Process(std::span<const audio::ObjectBuffer>(objects, count), frames, gain);
    Release(*layout, role.number);
    return heard;
}

}  // namespace ampify::win::audio_hooks::detail
