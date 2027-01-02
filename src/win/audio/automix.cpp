// AutoMix on Apple Music for Windows. Apple's queue player (an AVCFQueuePlayer of AVFoundationCF.dll, in
// AMPLibraryAgent.exe) moves on to the next song while a second AVCFPlayer of Ampify's own plays the end of the
// current one, on the same asset, into an output stream of its own that the audio hooks keep silent: its samples go
// to the deck (src/core/automix/mix_deck.hpp), which mixes them into Apple's stream. What this rests on was measured
// on 12/11/2026: a player sent to a device by name
// (AVCFPlayerSetAudioDeviceUID) gets a stream of its own; audio mixes, processing taps, rates and track switches do
// nothing for Apple Music's streams, so volumes, filters and speed are the deck's; a forward end time on the current
// item with a seek of the queued next one switches without a gap. Nothing here touches FairPlay: the second player
// uses Apple's own asset through the public player API, and the deck sees decoded samples on their way out.

#include "automix.hpp"

#include <windows.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "../../../extensions/atmos-leveler/format_detection.hpp"
#include "../../core/audio/audio_share.hpp"
#include "../../core/automix/mix_deck.hpp"
#include "../system/hook.hpp"
#include "../system/win_common.hpp"
#include "audio_hooks.hpp"
#include "audio_sharing.hpp"
#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks {

namespace {

using detail::AddressOf;
using detail::FromAddress;
using detail::Note;
using detail::PlayerDllWide;

constexpr unsigned kUtf8 = 0x08000100;
// Apple's stream for the next song is looked for from this long before the switch is due: the mix thread may read the
// song's time late, Apple's player holding its lock up to 0.37 s (20/11/2026).
constexpr double kAppleStreamEarly = 1.0;
// Apple's queue moving on this close to the end a mix gave its song is the mix's switch: Apple's agent advances it
// there itself now and then (20/11/2026, once in a dozen mixes), and a skip so late lands on the plan anyway.
constexpr double kAdvanceAtEnd = 0.5;

CMTime Seconds(double seconds) {
    return CMTime{static_cast<std::int64_t>(std::llround(seconds * 1e6)), 1000000, kTimeValid, 0};
}

std::optional<double> ToSeconds(const CMTime& time) {
    if (!(time.flags & kTimeValid) || time.timescale <= 0) return std::nullopt;
    return static_cast<double>(time.value) / time.timescale;
}

// AVFoundationCF and CoreFoundation, read once. A missing function leaves AutoMix unavailable, never half working.
struct Api {
    void*(__cdecl* copyCurrentItem)(void*) = nullptr;
    const void*(__cdecl* copyItems)(void*) = nullptr;
    void*(__cdecl* itemAsset)(void*) = nullptr;
    CMTime(__cdecl* itemTime)(void*) = nullptr;
    CMTime(__cdecl* itemDuration)(void*) = nullptr;
    void(__cdecl* seekItem)(void*, CMTime) = nullptr;
    void(__cdecl* seekItemTolerance)(void*, CMTime, CMTime, CMTime) = nullptr;  // time, tolerance before and after
    void(__cdecl* endTime)(void*, CMTime) = nullptr;
    void*(__cdecl* createItem)(void*, void*, void*) = nullptr;
    void*(__cdecl* createPlayer)(void*, void*, void*, void*) = nullptr;
    void(__cdecl* seekPlayer)(void*, CMTime) = nullptr;
    void(__cdecl* play)(void*) = nullptr;
    void(__cdecl* pause)(void*) = nullptr;
    float(__cdecl* rate)(void*) = nullptr;
    CMTime(__cdecl* playerTime)(void*) = nullptr;
    void(__cdecl* setVolume)(void*, float) = nullptr;
    void(__cdecl* setDevice)(void*, const void*) = nullptr;
    const void*(__cdecl* copyUrl)(void*) = nullptr;
    long long(__cdecl* arrayCount)(const void*) = nullptr;
    const void*(__cdecl* arrayAt)(const void*, long long) = nullptr;
    const void*(__cdecl* urlString)(const void*) = nullptr;
    unsigned char(__cdecl* cstring)(const void*, char*, long long, unsigned) = nullptr;
    const void*(__cdecl* makeString)(const void*, const wchar_t*, long long) = nullptr;
    const void*(__cdecl* retain)(const void*) = nullptr;
    void(__cdecl* release)(const void*) = nullptr;
    const void*(__cdecl* copyTracks)(void*) = nullptr;
    const void*(__cdecl* copyTrackAsset)(const void*) = nullptr;
    const void*(__cdecl* copyFormats)(const void*) = nullptr;
    const void*(__cdecl* copyDescription)(const void*) = nullptr;
    // Optional: without them the second player plays the stream's first version, not Apple's player's.
    unsigned long long(__cdecl* variantPrefs)(void*) = nullptr;
    void(__cdecl* setVariantPrefs)(void*, unsigned long long) = nullptr;
    // Optional: Apple's Sound Enhancer and equalizer, a tap on the items of its player.
    const void*(__cdecl* audioTap)(void*) = nullptr;
    void(__cdecl* setAudioTap)(void*, const void*) = nullptr;
    const void*(__cdecl* copyVariant)(void*) = nullptr;  // optional: which version each player decodes, for the journal
    // Optional: Sing asks for stereo with them on a Dolby Atmos song.
    void(__cdecl* setStrategy)(void*, const void*) = nullptr;
    const void*(__cdecl* copyStrategy)(void*) = nullptr;
    const void* preferStereo = nullptr;  // AVCFPlayerMultichannelAudioStrategy_PreferStereo, a CFString
    const void* matchDevice = nullptr;   // ..._MatchMultichannelTrackPreferenceToAudioDevice, Apple's at each play
    // Optional: tell Apple's queue player apart when it was made before the hooks (Adopt).
    unsigned long(__cdecl* typeOf)(const void*) = nullptr;
    unsigned long(__cdecl* queueType)() = nullptr;
    bool ready = false;
};

const Api& A() {
    static const Api api = [] {
        Api a;
        HMODULE av = GetModuleHandleW(PlayerDllWide());
        HMODULE cf = GetModuleHandleW(L"CoreFoundation.dll");
        if (!av || !cf) return a;
        auto get = [](HMODULE module, const char* name) { return reinterpret_cast<void*>(GetProcAddress(module, name)); };
        a.copyCurrentItem = FromAddress<decltype(a.copyCurrentItem)>(get(av, "AVCFPlayerCopyCurrentItem"));
        a.copyItems = FromAddress<decltype(a.copyItems)>(get(av, "AVCFQueuePlayerCopyCurrentItems"));
        a.itemAsset = FromAddress<decltype(a.itemAsset)>(get(av, "AVCFPlayerItemGetAsset"));
        a.itemTime = FromAddress<decltype(a.itemTime)>(get(av, "AVCFPlayerItemGetCurrentTime"));
        a.itemDuration = FromAddress<decltype(a.itemDuration)>(get(av, "AVCFPlayerItemGetDuration"));
        a.seekItem = FromAddress<decltype(a.seekItem)>(get(av, "AVCFPlayerItemSeekToTime"));
        a.seekItemTolerance =
            FromAddress<decltype(a.seekItemTolerance)>(get(av, "AVCFPlayerItemSeekToTimeWithTolerance"));
        a.endTime = FromAddress<decltype(a.endTime)>(get(av, "AVCFPlayerItemSetForwardPlaybackEndTime"));
        a.createItem = FromAddress<decltype(a.createItem)>(get(av, "AVCFPlayerItemCreateWithAsset"));
        a.createPlayer = FromAddress<decltype(a.createPlayer)>(get(av, "AVCFPlayerCreateWithPlayerItemAndOptions"));
        a.seekPlayer = FromAddress<decltype(a.seekPlayer)>(get(av, "AVCFPlayerSeekToTime"));
        a.play = FromAddress<decltype(a.play)>(get(av, "AVCFPlayerPlay"));
        a.pause = FromAddress<decltype(a.pause)>(get(av, "AVCFPlayerPause"));
        a.rate = FromAddress<decltype(a.rate)>(get(av, "AVCFPlayerGetRate"));
        a.playerTime = FromAddress<decltype(a.playerTime)>(get(av, "AVCFPlayerGetCurrentTime"));
        a.setVolume = FromAddress<decltype(a.setVolume)>(get(av, "AVCFPlayerSetVolume"));
        a.setDevice = FromAddress<decltype(a.setDevice)>(get(av, "AVCFPlayerSetAudioDeviceUID"));
        a.copyUrl = FromAddress<decltype(a.copyUrl)>(get(av, "AVCFURLAssetCopyURL"));
        a.arrayCount = FromAddress<decltype(a.arrayCount)>(get(cf, "CFArrayGetCount"));
        a.arrayAt = FromAddress<decltype(a.arrayAt)>(get(cf, "CFArrayGetValueAtIndex"));
        a.urlString = FromAddress<decltype(a.urlString)>(get(cf, "CFURLGetString"));
        a.cstring = FromAddress<decltype(a.cstring)>(get(cf, "CFStringGetCString"));
        a.makeString = FromAddress<decltype(a.makeString)>(get(cf, "CFStringCreateWithCharacters"));
        a.retain = FromAddress<decltype(a.retain)>(get(cf, "CFRetain"));
        a.release = FromAddress<decltype(a.release)>(get(cf, "CFRelease"));
        a.copyTracks = FromAddress<decltype(a.copyTracks)>(get(av, "AVCFPlayerItemCopyTracks"));
        a.copyTrackAsset = FromAddress<decltype(a.copyTrackAsset)>(get(av, "AVCFPlayerItemTrackCopyAssetTrack"));
        a.copyFormats = FromAddress<decltype(a.copyFormats)>(get(av, "AVCFAssetTrackCopyFormatDescriptions"));
        a.copyDescription = FromAddress<decltype(a.copyDescription)>(get(cf, "CFCopyDescription"));
        a.variantPrefs = FromAddress<decltype(a.variantPrefs)>(get(av, "AVCFPlayerItemGetVariantPreferences"));
        a.setVariantPrefs = FromAddress<decltype(a.setVariantPrefs)>(get(av, "AVCFPlayerItemSetVariantPreferences"));
        a.audioTap = FromAddress<decltype(a.audioTap)>(get(av, "AVCFPlayerItemGetAudioTapProcessor"));
        a.setAudioTap = FromAddress<decltype(a.setAudioTap)>(get(av, "AVCFPlayerItemSetAudioTapProcessor"));
        a.copyVariant = FromAddress<decltype(a.copyVariant)>(get(av, "AVCFPlayerItemCopyCurrentStableVariantID"));
        a.setStrategy = FromAddress<decltype(a.setStrategy)>(get(av, "AVCFPlayerSetMultichannelAudioStrategy"));
        a.copyStrategy = FromAddress<decltype(a.copyStrategy)>(get(av, "AVCFPlayerCopyMultichannelAudioStrategy"));
        auto constant = [&](const char* name) {
            auto* value = static_cast<const void* const*>(get(av, name));  // an exported CFStringRef variable
            return value ? *value : nullptr;
        };
        a.preferStereo = constant("AVCFPlayerMultichannelAudioStrategy_PreferStereo");
        a.matchDevice = constant("AVCFPlayerMultichannelAudioStrategy_MatchMultichannelTrackPreferenceToAudioDevice");
        a.typeOf = FromAddress<decltype(a.typeOf)>(get(cf, "CFGetTypeID"));
        a.queueType = FromAddress<decltype(a.queueType)>(get(av, "AVCFQueuePlayerGetTypeID"));
        a.ready = a.copyTracks && a.copyTrackAsset && a.copyFormats && a.copyDescription && a.copyCurrentItem &&
                  a.copyItems && a.itemAsset && a.itemTime && a.itemDuration && a.seekItem &&
                  a.endTime && a.createItem && a.createPlayer && a.seekPlayer && a.play && a.pause && a.rate &&
                  a.playerTime && a.setVolume && a.setDevice && a.copyUrl && a.arrayCount && a.arrayAt &&
                  a.urlString && a.cstring && a.makeString && a.retain && a.release;
        return a;
    }();
    return api;
}

// A CoreFoundation reference released at the end of the scope.
class Ref {
public:
    explicit Ref(const void* object = nullptr) : m_object(object) {}
    ~Ref() {
        if (m_object) A().release(m_object);
    }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    const void* get() const { return m_object; }
    void* item() const { return const_cast<void*>(m_object); }
    explicit operator bool() const { return m_object != nullptr; }

private:
    const void* m_object;
};

// Apple's queue player and what it was made with, seen when Apple creates it. Kept alive here.
std::atomic<void*> g_queue{nullptr};
std::atomic<void*> g_options{nullptr};
std::atomic<void*> g_notify{nullptr};

// The notification queue for the second player: Apple's, or, for its player found after it was made (Adopt), one of
// Ampify's own, made once with Apple's libdispatch and kept for the life of the process, as Apple keeps its own.
void* NotifyQueue() {
    if (void* apples = g_notify.load()) return apples;
    static std::atomic<void*> own{nullptr};  // made by the mix thread only; kept once made
    if (void* made = own.load()) return made;
    using Create_t = void*(__cdecl*)(const char*, void*);
    HMODULE dispatch = GetModuleHandleW(L"libdispatch.dll");
    auto create = dispatch ? FromAddress<Create_t>(reinterpret_cast<void*>(
                                 GetProcAddress(dispatch, "dispatch_queue_create")))
                           : nullptr;
    own = create ? create("ampify.automix", nullptr) : nullptr;  // a serial queue
    return own.load();
}

// The options for the second player: Apple's, or for its player found after it was made, the same made anew. Apple's
// read on 08/12/2026: these three keys, each true. Made once and kept, as Apple's are; null if one is missing.
void* OptionsLikeApples() {
    if (void* apples = g_options.load()) return apples;
    static void* const own = []() -> void* {
        HMODULE av = GetModuleHandleW(PlayerDllWide());
        HMODULE cf = GetModuleHandleW(L"CoreFoundation.dll");
        if (!av || !cf) return nullptr;
        auto get = [](HMODULE module, const char* name) { return reinterpret_cast<void*>(GetProcAddress(module, name)); };
        auto variable = [&](HMODULE module, const char* name) -> const void* {  // an exported CoreFoundation object
            auto* value = static_cast<const void* const*>(get(module, name));
            return value ? *value : nullptr;
        };
        using Create_t = void*(__cdecl*)(const void*, const void**, const void**, long long, const void*, const void*);
        auto create = FromAddress<Create_t>(get(cf, "CFDictionaryCreate"));
        const void* keyCallbacks = get(cf, "kCFTypeDictionaryKeyCallBacks");  // structures: passed by address
        const void* valueCallbacks = get(cf, "kCFTypeDictionaryValueCallBacks");
        const void* yes = variable(cf, "kCFBooleanTrue");
        const void* keys[] = {variable(av, "AVCFPlayerAppliesMediaSelectionCriteriaAutomaticallyKey"),
                              variable(av, "AVCFPlayerOptionKey_SupportsAdvanceTimeForOverlappedPlayback"),
                              variable(av, "AVCFPlayerAllowWindowsMediaFoundationPlayerUsageKey")};
        const void* values[] = {yes, yes, yes};
        if (!create || !keyCallbacks || !valueCallbacks || !yes) return nullptr;
        if (std::any_of(std::begin(keys), std::end(keys), [](const void* key) { return !key; })) return nullptr;
        return create(nullptr, keys, values, std::size(keys), keyCallbacks, valueCallbacks);
    }();
    return own;
}

// The wish for the songs' stereo versions, Sing's (WantStereo) or AutoMix's (PreferStereo), and whether Apple's queue
// player was asked for them through its multichannel strategy, changed under g_strategyLock.
std::atomic<bool> g_singWantsStereo{false};
std::atomic<bool> g_mixWantsStereo{false};
std::atomic<bool> g_speedWantsStereo{false};  // a speed other than normal: Ampify plays only the stereo stream at it
std::atomic<bool> g_outputWantsStereo{false};  // Windows' output is one set to stereo in the settings
std::atomic<bool> g_stereoWanted{false};      // any
void HoldStereo();
bool StrategyUsable();
std::mutex g_strategyLock;
const void* g_appleStrategy = nullptr;  // retained; what the player had before stereo was held, or Apple's since
bool g_stereoHeld = false;

bool StereoHeld() {
    std::lock_guard lock(g_strategyLock);
    return g_stereoHeld;
}

// The song a queue item plays, named by its stream address without the query (which carries per-session values).
std::string NameOf(void* item) {
    if (!item) return {};
    void* asset = A().itemAsset(item);
    if (!asset) return {};
    Ref url(A().copyUrl(asset));
    if (!url) return {};
    const void* text = A().urlString(url.get());
    char buffer[2048] = {};
    if (!text || !A().cstring(text, buffer, sizeof(buffer), kUtf8)) return {};
    std::string name = buffer;
    return name.substr(0, name.find('?'));
}

// AVCFPlayerItemSeekToTime allows any tolerance and lands on a packet of the stream: measured on 12/11/2026, the next
// song of a mix came in 49 ms behind its point, an audible flam on the beat. A zero tolerance lands on the sample.
void SeekItemExactly(void* item, double seconds) {
    const CMTime zero{0, 1, kTimeValid, 0};
    if (A().seekItemTolerance) {
        A().seekItemTolerance(item, Seconds(seconds), zero, zero);
    } else {
        A().seekItem(item, Seconds(seconds));
    }
}

double DurationOf(void* item) {
    std::optional<double> seconds = ToSeconds(A().itemDuration(item));
    return seconds && std::isfinite(*seconds) && *seconds > 0 ? *seconds : 0;
}

// Who a song is, from the options Apple made its asset with: under the alternative configuration, MediaIdentifier
// ("aadamid=1607320391,adamid=1607320391,sadamid=1607320391,": the catalog id) and StorefrontID ("143442-3,42": the
// store, France here). Optional: AutoMix plays without it, only less well.
struct SongIdentity {
    std::string catalogId;
    std::string storefront;  // the store's number, such as 143442
};

SongIdentity IdentityOf(void* item) {
    struct Keys {
        const void*(__cdecl* copyOptions)(void*) = nullptr;
        const void*(__cdecl* value)(const void*, const void*) = nullptr;
        const void* alternative = nullptr;
        const void* media = nullptr;
        const void* storefront = nullptr;
    };
    static const Keys keys = [] {
        Keys k;
        HMODULE av = GetModuleHandleW(PlayerDllWide());
        HMODULE cf = GetModuleHandleW(L"CoreFoundation.dll");
        if (!av || !cf) return k;
        auto constant = [av](const char* name) {
            void* address = reinterpret_cast<void*>(GetProcAddress(av, name));
            return address ? *static_cast<const void* const*>(address) : nullptr;
        };
        k.copyOptions = FromAddress<decltype(k.copyOptions)>(
            reinterpret_cast<void*>(GetProcAddress(av, "AVCFURLAssetCopyCreationOptions")));
        k.value = FromAddress<decltype(k.value)>(reinterpret_cast<void*>(GetProcAddress(cf, "CFDictionaryGetValue")));
        k.alternative = constant("AVCFURLAssetAlternativeConfigurationOptionsKey");
        k.media = constant("AVCFURLAssetAlternativeConfigurationMediaIdentifierKey");
        k.storefront = constant("AVCFURLAssetAlternativeConfigurationStorefrontIDKey");
        return k;
    }();
    SongIdentity identity;
    if (!item || !keys.copyOptions || !keys.value || !keys.alternative || !keys.media) return identity;
    void* asset = A().itemAsset(item);
    if (!asset) return identity;
    Ref options(keys.copyOptions(asset));
    const void* alternative = options ? keys.value(options.get(), keys.alternative) : nullptr;
    if (!alternative) return identity;
    auto text = [&](const void* key) -> std::string {
        const void* value = key ? keys.value(alternative, key) : nullptr;
        char buffer[256] = {};
        if (!value || !A().cstring(value, buffer, sizeof(buffer), kUtf8)) return {};
        return buffer;
    };
    // "adamid=" itself, not the end of "aadamid=" or "sadamid="
    std::string media = "," + text(keys.media);
    size_t at = media.find(",adamid=");
    if (at != std::string::npos) {
        size_t start = at + 8;
        size_t end = media.find(',', start);
        identity.catalogId = media.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }
    std::string store = text(keys.storefront);
    identity.storefront = store.substr(0, store.find_first_not_of("0123456789"));
    bool digits = !identity.catalogId.empty() &&
                  identity.catalogId.find_first_not_of("0123456789") == std::string::npos;
    if (!digits) identity.catalogId.clear();
    return identity;
}

// The text CoreFoundation gives for an object, empty when there is none. CFStringGetCString gives nothing when the
// text does not fit: a Dolby Atmos format runs past 1024 bytes (found on 16/11/2026, the song then counted as
// neither), so the room is large. Asked several times a second while Sing is on: made once per thread.
std::string DescriptionOf(const void* object) {
    thread_local std::vector<char> buffer(64 * 1024);
    Ref text(object ? A().copyDescription(object) : nullptr);
    const auto room = static_cast<long long>(buffer.size());
    if (!text || !A().cstring(text.get(), buffer.data(), room, kUtf8)) return {};
    return buffer.data();
}

// The format descriptions of an item's tracks, or nothing before its tracks are loaded.
std::optional<std::vector<std::string>> TrackDescriptions(void* item) {
    Ref tracks(A().copyTracks(item));
    if (!tracks) return std::nullopt;
    std::vector<std::string> descriptions;
    for (long long i = 0; i < A().arrayCount(tracks.get()); i++) {
        Ref asset(A().copyTrackAsset(A().arrayAt(tracks.get(), i)));
        if (!asset) continue;
        Ref formats(A().copyFormats(asset.get()));
        if (!formats) continue;
        for (long long j = 0; j < A().arrayCount(formats.get()); j++) {
            std::string text = DescriptionOf(A().arrayAt(formats.get(), j));
            if (!text.empty()) descriptions.push_back(std::move(text));
        }
    }
    return descriptions;
}

// Whether the item's sound is Dolby Atmos, once its tracks are loaded (the next song's are not): Apple's player then
// renders spatial objects and no stereo stream. The format descriptions of its tracks tell
// (atmos-leveler/format_detection.hpp).
std::optional<bool> InAtmos(void* item) {
    const std::optional<std::vector<std::string>> descriptions = TrackDescriptions(item);
    if (!descriptions) return std::nullopt;
    const atmos::TrackKind kind = atmos::ClassifyDescriptions(*descriptions);
    if (kind == atmos::TrackKind::Unknown) return std::nullopt;
    return kind == atmos::TrackKind::Atmos;
}

// The version of the song an item plays (AVCFPlayerItemCopyCurrentStableVariantID), empty when unknown.
std::string VersionOf(void* item) {
    if (!A().copyVariant || !item) return {};
    Ref variant(A().copyVariant(item));
    return variant ? atmos::VariantIdFromDescription(DescriptionOf(variant.get())) : std::string();
}

// The codec of an item's sound, from its tracks' descriptions ("mediaSubType:'qlac'"), for the journal.
std::string CodecOf(void* item) {
    constexpr std::string_view kMarker = "mediaSubType:'";
    for (const std::string& text : TrackDescriptions(item).value_or(std::vector<std::string>{})) {
        if (text.find("mediaType:'soun'") == std::string::npos) continue;
        const size_t at = text.find(kMarker);
        if (at == std::string::npos || at + kMarker.size() + 4 > text.size()) continue;
        const std::string code = text.substr(at + kMarker.size(), 4);
        if (code == "qlac" || code == "alac") return "lossless";
        if (code == "qaac" || code == "aac ") return "AAC";
        return code;
    }
    return "codec unknown";
}

// The answer for the song playing, kept a second: Sing asks ten times a second, and each answer copies every format
// description through CoreFoundation (a sixth of Sing's thread on 17/11/2026). The item is retained so its address
// cannot come back as another song's. A change of strategy forgets it, and Apple then loads the new tracks a moment
// later, which the second's limit catches; an answer worked out across the change is not kept (the generation).
struct AtmosMemo {
    std::mutex lock;
    const void* item = nullptr;
    bool atmos = false;
    std::chrono::steady_clock::time_point at;
    unsigned long long generation = 0;
};
AtmosMemo g_atmosMemo;
constexpr auto kAtmosMemoLasts = std::chrono::seconds(1);

void ForgetAtmos() {
    const void* drop = nullptr;
    {
        std::lock_guard lock(g_atmosMemo.lock);
        drop = std::exchange(g_atmosMemo.item, nullptr);
        g_atmosMemo.generation++;
    }
    if (drop) A().release(drop);
}

std::optional<bool> InAtmosRemembered(void* item) {
    unsigned long long generation = 0;
    {
        std::lock_guard lock(g_atmosMemo.lock);
        const bool fresh = std::chrono::steady_clock::now() - g_atmosMemo.at < kAtmosMemoLasts;
        if (g_atmosMemo.item == item && fresh) return g_atmosMemo.atmos;
        generation = g_atmosMemo.generation;
    }
    const std::optional<bool> atmos = InAtmos(item);
    if (!atmos) return atmos;  // tracks not loaded yet: asked again next time
    const void* drop = A().retain(item);
    {
        std::lock_guard lock(g_atmosMemo.lock);
        if (g_atmosMemo.generation == generation) {
            std::swap(drop, g_atmosMemo.item);
            g_atmosMemo.atmos = *atmos;
            g_atmosMemo.at = std::chrono::steady_clock::now();
        }
    }
    if (drop) A().release(drop);  // the one held before, or this one when a change came meanwhile
    return atmos;
}

double SteadySeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Where both songs become one sound. The audio threads reach it through detail::AutoMixMain and AutoMixTail, and
// only while g_deckOpen says there is a mix: the rest of the time Apple's stream costs one load.
automix::MixDeck g_deck;
std::atomic<bool> g_deckOpen{false};
std::atomic<int> g_deckChannels{2};  // what the deck was opened on: a stream of another width is none of its own

// How evenly the second player's stream is fed during a mix. The old song leaves in its blocks: a block that comes
// late is a hole in the old song, which no recording of the stream itself would show.
struct Feed {
    std::atomic<bool> live{false};  // the old song is leaving in the blocks that come
    std::atomic<double> start{0};   // steady seconds at the first of them, 0 before any
    std::atomic<long long> frames{0};
    std::atomic<double> earliest{0};  // a block's arrival against an even feed, seconds
    std::atomic<double> latest{0};
    // Once the second player is paused for what Sing still holds (QuietGhost): its stream's frames since, which tell
    // whether a paused player's stream keeps running.
    std::atomic<bool> quiet{false};
    std::atomic<bool> crawling{false};  // it plays on slowed down: what it gives is no longer the song
    std::atomic<long long> quietFrames{0};
    std::atomic<int> rate{0};
};
Feed g_feed;

constexpr float kLoopCrawl = 0.1f;  // under a loop (SlowGhost): the last bar's loop can start a second before A's end
bool SetGhostRate(void* player, float rate);

// The default output's id, as Windows names it: a player sent there by name gets a stream of its own.
std::wstring DefaultEndpoint() {
    std::wstring id;
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* devices = nullptr;
    IMMDevice* device = nullptr;
    LPWSTR text = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&devices))) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) && SUCCEEDED(device->GetId(&text))) {
        id = text;
    }
    if (text) CoTaskMemFree(text);
    if (device) device->Release();
    if (devices) devices->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return id;
}

// Where the player is in a song as it is heard: Apple's clock, less what a glide left it ahead by (GlideClock). An end
// given to a song is kept by that clock (ArmSwitch).
std::optional<double> SongTime(void* item) {
    const std::optional<double> clock = ToSeconds(A().itemTime(item));
    return clock ? std::optional<double>(*clock - detail::GlideClockAhead(item)) : std::nullopt;
}

// The end of a song no mix gives one: its own (an invalid time), or, by a clock left behind in a glide, where its sound
// is over. Apple's player had it play faster than it counted on and would start the next song when it had planned to:
// 3 s of silence after a song brought down from 1.23 times its speed in 26 s (26/12/2026).
constexpr double kClockBehind = 0.1;
CMTime OwnEnd(void* item) {
    const double ahead = detail::GlideClockAhead(item);
    const std::optional<double> duration = ToSeconds(A().itemDuration(item));
    if (ahead > -kClockBehind || !duration || !std::isfinite(*duration) || *duration <= 0) return CMTime{0, 0, 0, 0};
    return Seconds(*duration + ahead);
}

// Lets go of a second player of a Dolby Atmos song once what it was last told is done. CoreMedia sets such a player's
// volume from a thread of its own, which does not hold the engine: the agent crashed when the player was already gone,
// the volume 0 of StopGhost still to set (26/12/2026). Silent and paused meanwhile.
constexpr auto kAtmosPlayerStays = std::chrono::seconds(2);
void ReleaseLater(void* player, void* item) {
    std::thread([player, item] {
        std::this_thread::sleep_for(kAtmosPlayerStays);
        A().release(player);
        if (item) A().release(item);
    }).detach();
}

// The two players and the deck of a mix, as the session drives them (mix_session.hpp). Called with the session's
// lock held.
class AvcfDecks : public automix::MixDecks {
public:
    // The queue's current (A) and next (B) items when the plan was taken. Retained until the next plan.
    void Songs(void* current, void* next) {
        Hold(m_source, current);
        Hold(m_target, next);
        m_plannedSource = m_source;
        m_plannedTarget = m_target;
    }

    // From Apple's threads: what an item Apple's queue lets go of is to the plan, for the journal and the mix.
    // `current` is the item the queue played just before.
    enum class Role { Next, Playing, MixedOut, Later };
    Role RoleOf(const void* item, const void* current) const {
        if (!item || item == m_plannedTarget.load()) return Role::Next;
        if (item != m_plannedSource.load()) return Role::Later;
        return current == m_plannedTarget.load() ? Role::MixedOut : Role::Playing;
    }

    std::optional<double> MainTime() override {
        void* queue = g_queue.load();
        if (!queue) return std::nullopt;
        Ref item(A().copyCurrentItem(queue));
        if (!item) return std::nullopt;
        return SongTime(item.item());
    }

    std::string NextItem() override {
        void* queue = g_queue.load();
        if (!queue) return {};
        Ref items(A().copyItems(queue));
        if (!items || A().arrayCount(items.get()) < 2) return {};
        return NameOf(const_cast<void*>(A().arrayAt(items.get(), 1)));
    }

    bool MainOnNext() override {
        void* queue = g_queue.load();
        if (!queue || !m_target) return false;
        Ref item(A().copyCurrentItem(queue));
        return item.get() == m_target;
    }

    // From Apple's threads: its player is on the song a switch is armed for, at the end it was given or past it.
    bool AtArmedEnd() const {
        void* armed = m_switchItem.load();
        void* queue = g_queue.load();
        if (!armed || !queue) return false;
        Ref current(A().copyCurrentItem(queue));
        if (current.item() != armed) return false;
        const std::optional<double> time = SongTime(current.item());
        return time && *time >= m_switchEnd.load() - kAdvanceAtEnd;
    }

    // From any thread: where Apple's player is to leave `item` for the next song, or -1 when no switch is armed on it.
    double SwitchEndOf(const void* item) const {
        const void* armed = m_switchItem.load();
        return armed && armed == item ? m_switchEnd.load() : -1;
    }

    double SoundHeldBack() override { return detail::SingLag(); }

    bool StartGhost(const automix::MixPlan& plan) override {
        StopGhost();
        // Apple's Dolby Atmos objects while they play, one channel each; its stereo stream otherwise. The second
        // player, made fresh with no strategy, plays the same version: objects of its own, or stereo.
        const detail::StreamLayout layout = detail::MainLayout();
        void* asset = m_source ? A().itemAsset(m_source) : nullptr;
        const std::wstring endpoint = DefaultEndpoint();
        void* notify = NotifyQueue();
        if (!asset || layout.rate == 0 || layout.channels > automix::MixDeck::kMaxChannels || endpoint.empty() ||
            !notify) {
            return false;
        }
        m_ghostItem = A().createItem(nullptr, asset, notify);
        if (!m_ghostItem) return false;
        // The version of the song Apple's player plays, lossless when it does: left to itself the item plays the
        // stream's first, lossy one (seen: Apple's on its lossless variant, this one on the first compressed).
        if (A().variantPrefs && A().setVariantPrefs) A().setVariantPrefs(m_ghostItem, A().variantPrefs(m_source));
        // With Apple's Sound Enhancer or equalizer on, this item needs them too, or the copy is another sound than
        // Apple's (-13.6 dB, 23/12/2026, issue #5).
        if (const void* apples = A().audioTap && A().setAudioTap ? A().audioTap(m_source) : nullptr) {
            Ref tap(detail::CreateEffectsTap(apples));
            if (tap) A().setAudioTap(m_ghostItem, tap.get());
            Note(tap ? "AutoMix: Apple's sound effects put on the second player"
                     : "AutoMix: Apple's sound effects could not be put on the second player");
        }
        m_ghost = A().createPlayer(nullptr, m_ghostItem, OptionsLikeApples(), notify);
        if (!m_ghost) {
            A().release(m_ghostItem);
            m_ghostItem = nullptr;
            return false;
        }
        // Sent to the default output by name, as Apple's own player is not. Silent until its stream is seen and is
        // the deck's (SeekGhost): from then on only what the deck writes there is heard.
        Ref uid(A().makeString(nullptr, endpoint.c_str(), static_cast<long long>(endpoint.size())));
        A().setDevice(m_ghost, uid.get());
        // Made fresh, it takes the stereo versions Sing asked Apple's player for, so that its sound is a stereo stream.
        if (StereoHeld() && A().setStrategy && A().preferStereo) A().setStrategy(m_ghost, A().preferStereo);
        A().setVolume(m_ghost, 0.0f);
        m_versions.clear();
        m_channels = layout.channels;
        g_deckChannels = layout.channels;
        g_deck.Open(layout.rate, automix::HoldFor(plan), layout.channels);
        if (layout.channels != 2) {
            Note("AutoMix: mixing out of Dolby Atmos, " + std::to_string(layout.channels) + " objects at " +
                 std::to_string(layout.rate) + " Hz");
        }
        if (automix::Glides(plan)) {
            g_deck.SetGlide(plan.keys.front().at, plan.glideTo, plan.rate);
        } else if (automix::Stretches(plan)) {
            g_deck.SetStretch(automix::CarryFrom(plan), plan.keys.front().at, plan.rate);
        }
        if (automix::Echoes(plan)) g_deck.SetEcho(plan.echo.delay, plan.echo.feedback, plan.echo.level, plan.echo.lowPass);
        if (automix::Loops(plan)) g_deck.SetLoop(plan.loop.from, plan.loop.length, plan.loop.rolls);
        if (automix::Gates(plan)) g_deck.SetGate(plan.gate);
        if (automix::VoicesOut(plan)) g_deck.SetVoiceOut(plan.voiceOut);
        if (automix::Reverbs(plan)) g_deck.SetReverb();
        if (plan.remix) {
            g_deck.SetRemix(*plan.remix, plan.remix->tempo * plan.rate, plan.keys.front().at, plan.keys.back().at);
        }
        g_feed.start = 0;
        g_feed.live = false;
        g_feed.quiet = g_feed.crawling = false;
        g_feed.quietFrames = 0;
        detail::SingTailNewMix();
        g_deckOpen = true;
        detail::ExpectTailStreams(true);
        A().play(m_ghost);
        return true;
    }

    std::optional<double> GhostTime() override {
        if (!m_ghost) return std::nullopt;
        return ToSeconds(A().playerTime(m_ghost));
    }

    bool GhostCaptured() override { return detail::TailStreamsClaimed() && g_deck.TailSeconds() > 0; }

    void SeekGhost(double to) override {
        if (!m_ghost) return;
        // Exactly: with the default tolerance a seek far from what is loaded lands on the start of a segment of the
        // stream, seconds before its target (3.4 s measured on 12/11/2026).
        SeekItemExactly(m_ghostItem, to);
        A().setVolume(m_ghost, 1.0f);  // as decoded: the deck sets its level against Apple's own
    }

    void StopGhost() override {
        if (m_ghost) {
            A().setVolume(m_ghost, 0.0f);
            A().pause(m_ghost);
        }
        // Asked of its song too: with no spatial sound on the output, a Dolby Atmos one leaves as a stereo stream, from
        // the same engine. Not known yet, it is taken for one.
        if (m_ghost && (m_channels != 2 || InAtmos(m_ghostItem).value_or(true))) {
            ReleaseLater(m_ghost, m_ghostItem);
        } else {
            if (m_ghost) A().release(m_ghost);
            if (m_ghostItem) A().release(m_ghostItem);
        }
        m_ghost = m_ghostItem = nullptr;
        g_deckOpen = false;
        g_deck.Close();
        m_channels = 2;
        g_deckChannels = 2;
        detail::ForgetTailStreams();
        detail::SingTailNewMix();
    }

    void QuietGhost() override {
        // A paused player's spatial stream stops passing (16/12/2026), and the old song leaves through it: in Dolby
        // Atmos the second player plays on, and the mix is over before A is (GhostStreamEndsWithA).
        if (!m_ghost || m_channels != 2) return;
        g_feed.quietFrames = 0;
        g_feed.quiet = true;
        A().pause(m_ghost);
        Note("AutoMix: second player paused, its stream kept for what is left to play (Studio holds " +
             detail::Fixed(SoundHeldBack(), 2) + " s)");
    }

    bool GhostStreamEndsWithA() override { return detail::MainLayout().channels != 2; }

    void SlowGhost() override {
        if (!m_ghost) return;
        if (!SetGhostRate(m_ghost, kLoopCrawl)) return QuietGhost();
        g_feed.quietFrames = 0;
        g_feed.quiet = g_feed.crawling = true;
        Note("AutoMix: second player slowed down, its stream carries the loop");
    }

    bool LoopHeld() override { return g_deck.LoopHeld(); }

    void DropHeldBack() override { detail::SingTailDrop(); }
    void EndRemix() override { g_deck.EndRemix(); }

    // The user's volume as the deck must follow it. Stereo, Apple's stream comes after it and the second player's
    // before. Dolby Atmos, both players' objects come before it, and SpatialTailPass gives the second player's theirs.
    double DeckVolume() const { return m_channels == 2 ? detail::LastPlayerVolume() : 1.0; }

    std::optional<automix::DeckStep> Align() override {
        std::optional<double> ghost = GhostTime();
        std::optional<double> main = MainTime();
        if (!ghost || !main) return std::nullopt;
        m_versions = Versions(m_source, m_ghostItem);
        return g_deck.Align(*ghost - *main, *main, DeckVolume());
    }

    // Which versions of the song the two players decoded at the last search, for the journal: the copy is Apple's
    // own sound only when both decode the same one (issue #15). Under the decks' lock.
    const std::string& LastVersions() const { return m_versions; }

    std::optional<double> HeardTime() override { return g_deck.Time(); }
    std::optional<double> ApartDrift() override { return g_deck.ApartDrift(); }

    double CopyErrorDb() override { return g_deck.ResidualDb(); }

    // In Dolby Atmos, B comes on a stream of its own and A's went quiet when armed: no gap to count in samples.
    std::optional<double> SwitchGap() override {
        if (m_channels != 2) return std::nullopt;
        return g_deck.SwitchGap();
    }

    // Seen on 16/12/2026: an end set on a Dolby Atmos song, or a Dolby Atmos B sought in the queue, stops A's objects
    // within a tenth of a second and opens a stream of 10 near-silent objects. B sought only as A leaves the queue
    // starts cold, and the second player's sound then broke up for 2 s: the deck carries A before arming instead.
    bool ArmingSilencesA() override { return detail::MainLayout().channels != 2; }

    void SetGains(const automix::DeckGains& gains) override { g_deck.SetGains(gains, DeckVolume()); }

    void SetGainsAhead(const std::vector<std::pair<double, automix::DeckGains>>& points) override {
        g_deck.SetGainsAhead(points, DeckVolume());
    }

    // Apple's player is not told B's speed: each rate it is given while it plays silences its sound for 95 ms, and B
    // came 0.7 s late out of an eight-bar mix (23/12/2026). What its clock is ahead of the sound is taken off where
    // Apple reads it (ItemTime_Hook).
    void SettleNext() override { detail::SettleStreamGlide(); }

    bool Nudge(double seconds) override {
        const bool done = g_deck.Nudge(seconds);
        if (done) {
            Note("AutoMix: the old song set " + detail::Fixed(seconds * 1000, 1) + " ms back to meet the next one's beat");
        }
        return done;
    }

    bool ArmSwitch(double aEnd, double bAt, automix::Pace bPace) override {
        void* queue = g_queue.load();
        if (!queue || !m_target || !m_source) return false;
        Disarm(false);  // B is sought to its point just below
        Ref current(A().copyCurrentItem(queue));
        if (current.get() != m_source) return false;  // the plan's song is no longer the one playing
        // From about the switch on, the first new stream is Apple's, for B; any other still the second player's, which
        // can move to another version of the song as it plays (20/11/2026: at 96 kHz, taken for Apple's, +19 dB).
        const double left = aEnd - SongTime(current.item()).value_or(aEnd);
        detail::ExpectAppleStreamIn(std::max(0.0, left) - kAppleStreamEarly);
        m_armedItem = const_cast<void*>(A().retain(m_source));
        // Played at another speed from its first sample, B is heard later than it comes: it starts that much further on.
        if (bPace.seconds > 0) {
            bAt += g_deck.NextLead(bPace.from);
            detail::ArmStreamGlide(m_target, bAt, bPace.from, bPace.seconds);
        }
        SeekItemExactly(m_target, bAt);
        // By a clock 0.24 s ahead, B came in that much before its bar (25/12/2026).
        A().endTime(m_armedItem, Seconds(aEnd + detail::GlideClockAhead(m_armedItem)));
        m_switchEnd = aEnd;
        m_switchItem = m_armedItem;
        return true;
    }

    void Disarm(bool rewindNext) override {
        if (!m_armedItem) return;
        m_switchItem = nullptr;
        detail::DisarmStreamGlide();
        GiveOwnEnd(m_armedItem);
        if (rewindNext && m_target) SeekItemExactly(m_target, 0);
        A().release(m_armedItem);
        m_armedItem = nullptr;
        m_kept = false;
        Hold(m_keptNext, nullptr);
    }

    void KeepSwitch(double fadeFrom, double fadeTo) override {
        if (!m_armedItem) return;
        detail::DisarmStreamGlide();
        Hold(m_keptNext, m_target);  // a later plan may change m_target before the switch is taken back
        m_kept = true;
        // The plan's point of B was for the mix: without it, B mid-song sounds like a skip (issue #15). A seek of the
        // next item costs nothing heard.
        if (m_target) SeekItemExactly(m_target, 0);
        if (const std::optional<double> now = SongTime(m_armedItem)) {
            detail::FadeAppleOut(fadeFrom - *now, fadeTo - *now);
        }
    }

    // Under the decks' lock: the user sought, skipped or changed the queue while a switch kept by a failed mix waits.
    // Sought within A, A gets its own end back and B its start; skipped to B before the switch, B goes back to its
    // start; past the switch, B plays on where the plan put it.
    void UndoKeptSwitch(bool skipped) {
        if (!m_kept.load() || !m_armedItem) return;
        void* queue = g_queue.load();
        Ref current(queue ? A().copyCurrentItem(queue) : nullptr);
        const bool onA = current.item() == m_armedItem;
        const bool rewind = onA || (skipped && m_keptNext && current.item() == m_keptNext);
        m_kept = false;
        m_switchItem = nullptr;
        detail::FadeAppleOut(0, 0);  // none: A plays on as it is
        if (onA) GiveOwnEnd(m_armedItem);
        if (rewind && m_keptNext) SeekItemExactly(m_keptNext, 0);
        A().release(m_armedItem);
        m_armedItem = nullptr;
        Hold(m_keptNext, nullptr);
        if (rewind) Note("AutoMix: the switch left by the failed mix taken back");
    }

    // Under the decks' lock, ten times a second: the song that plays gets its end once its clock is known, and Apple's
    // back when that clock is right again (a seek). At a pause it gets it back at once: played on, its clock starts
    // afresh, and an end moved while it plays costs a tenth of a second of silence. A mix's switch is left alone.
    void KeepOwnEnd() {
        if (m_armedItem || (!m_endedItem && !detail::GlideClockKnown())) return;
        void* queue = g_queue.load();
        Ref current(queue ? A().copyCurrentItem(queue) : nullptr);
        if (!current) return;
        if (A().rate(queue) == 0) {
            if (current.item() == m_endedItem) A().endTime(m_endedItem, CMTime{});
            m_endedItem = nullptr;
            return;
        }
        if (current.item() != m_endedItem ? detail::GlideClockAhead(current.item()) < -kClockBehind
                                          : detail::GlideClockAhead(current.item()) == 0) {
            GiveOwnEnd(current.item());
        } else if (current.item() != m_endedItem) {
            m_endedItem = nullptr;
        }
    }

private:
    void GiveOwnEnd(void* item) {
        const CMTime end = OwnEnd(item);
        A().endTime(item, end);
        m_endedItem = (end.flags & kTimeValid) ? item : nullptr;
    }

    static void Hold(void*& slot, void* item) {
        if (slot) A().release(slot);
        slot = item ? const_cast<void*>(A().retain(item)) : nullptr;
    }

    static std::string Versions(void* apples, void* ghosts) {
        const std::string apple = VersionOf(apples);
        const std::string ghost = VersionOf(ghosts);
        if (apple.empty() || ghost.empty()) return {};
        if (apple == ghost) return "both players on the same version of the song (" + CodecOf(apples) + ")";
        return "the second player on another version of the song (" + CodecOf(ghosts) + ", Apple's " +
               CodecOf(apples) + ")";
    }

    std::string m_versions;
    int m_channels = 2;  // of the deck's streams: 2, or one per Dolby Atmos object

    void* m_source = nullptr;
    void* m_target = nullptr;
    void* m_ghost = nullptr;
    void* m_ghostItem = nullptr;
    void* m_armedItem = nullptr;
    void* m_endedItem = nullptr;  // the song given an end by OwnEnd, only to compare
    void* m_keptNext = nullptr;      // B of a switch kept by a failed mix (KeepSwitch)
    std::atomic<bool> m_kept{false};
    std::atomic<const void*> m_plannedSource{nullptr};  // m_source and m_target as Apple's threads see them,
    std::atomic<const void*> m_plannedTarget{nullptr};  // only to compare
    std::atomic<void*> m_switchItem{nullptr};  // m_armedItem as Apple's threads see it, only to compare
    std::atomic<double> m_switchEnd{0};         // the end it was given
};

class WinAutoMix : public AutoMixHost {
public:
    AutoMixState State() override {
        AutoMixState state;
        state.mix = m_session.GetStatus();
        void* queue = g_queue.load();
        if (!queue) {
            // Apple's player is only seen through the audio hooks: asked for here, they go in with the leveler off too.
            if (audio::SharedAudio* block = SharedAudioBlock()) audio::DemandSound(*block, SharedAudioNowMs());
            return state;
        }
        if (!A().ready) return state;
        detail::KeepStereoWish();
        state.available = true;
        state.playing = A().rate(queue) != 0.0f;
        Ref items(A().copyItems(queue));
        long long count = items ? A().arrayCount(items.get()) : 0;
        if (count >= 1) {
            void* current = const_cast<void*>(A().arrayAt(items.get(), 0));
            std::optional<double> time = SongTime(current);
            SongIdentity who = IdentityOf(current);
            state.current = AutoMixSong{NameOf(current), who.catalogId, who.storefront, time.value_or(0),
                                        DurationOf(current), InAtmos(current)};
        }
        if (count >= 2) {
            void* next = const_cast<void*>(A().arrayAt(items.get(), 1));
            SongIdentity who = IdentityOf(next);
            // Asked for stereo versions (Sing), the next song starts in stereo whatever versions it has.
            const std::optional<bool> atmos = StereoHeld() ? std::optional<bool>(false) : InAtmos(next);
            state.next = AutoMixSong{NameOf(next), who.catalogId, who.storefront, 0, DurationOf(next), atmos};
        }
        return state;
    }

    std::string Schedule(const automix::MixPlan& plan) override {
        void* queue = g_queue.load();
        if (!A().ready || !queue) return "Apple's player is not ready";
        Ref items(A().copyItems(queue));
        if (!items || A().arrayCount(items.get()) < 2) return "nothing comes next";
        void* current = const_cast<void*>(A().arrayAt(items.get(), 0));
        void* next = const_cast<void*>(A().arrayAt(items.get(), 1));
        if (NameOf(next) != plan.next) return "the next song changed";
        // A song outside the catalog (id 0) leaves the queue player when its turn comes, for the player of local files:
        // Apple changes its queue at the switch and the mix ends on a cut, seconds before the song's end (20/11/2026).
        if (IdentityOf(next).catalogId == "0") return "the next song is not from Apple Music's catalog";
        // The deck mixes into Apple's stereo stream, or its Dolby Atmos objects.
        if (detail::MainLayout().rate == 0) {
            // The script sends its plan again a second later. Only here, so a song with no mix ahead is left alone.
            if (detail::ReopenSongUnderWay()) return "this song began before the hooks, its stream is opened again first";
            return "the sound goes out neither as a stereo stream nor as objects";
        }
        // At another speed (Ampify.player.setRate), Apple's song no longer keeps the time the plan counts in.
        if (PlaybackRate() != 1.0) return "Apple's player plays at another speed";
        // Only a stereo stream can be played at another speed (player_rate.cpp).
        const bool atmos = detail::MainLayout().channels != 2 || (!StereoHeld() && InAtmos(next).value_or(false));
        if (automix::Glides(plan) && atmos) return "both songs change speed only in stereo";
        std::string refused;
        {
            // Start first: it puts back what a replaced plan changed, on that plan's song; then the new target.
            std::lock_guard<std::mutex> guard(m_deckLock);
            refused = m_session.Start(plan, DurationOf(current), DurationOf(next));
            if (refused.empty()) m_decks.Songs(current, next);
        }
        if (!refused.empty()) return refused;
        m_interrupt = nullptr;  // a pause or a seek from before this plan says nothing about it
        m_plans++;
        std::string also;
        if (automix::Cuts(plan)) also += ", a cut";
        if (automix::Echoes(plan)) also += ", an echo every " + detail::Fixed(plan.echo.delay, 3) + " s";
        if (automix::Loops(plan)) also += ", a loop of " + detail::Fixed(plan.loop.length, 3) + " s";
        if (automix::Reverbs(plan)) also += ", a reverb";
        if (automix::Glides(plan)) also += ", both songs to one tempo, " + detail::Fixed(plan.rate, 3) + " of this one's";
        Note("AutoMix: mix planned into the next song at " + detail::Fixed(plan.keys.front().at, 1) + " s" + also);
        Wake();
        return {};
    }

    void Cancel(const std::string& reason) override {
        m_session.Cancel(reason);
        Wake();
    }

    std::uint64_t Plans() override { return m_plans.load(); }

    void PreferStereo(bool want) override {
        g_mixWantsStereo = want;
        HoldStereo();
    }

    // Apple paused, sought, skipped or changed the queue: a mix in progress cannot stay in step. Called from Apple's
    // threads, inside its calls to AVFoundationCF: it takes no lock (the mix thread may be waiting on AVFoundationCF),
    // it only leaves a note the thread reads at its next tick.
    void Interrupt(const char* reason) {
        if (m_running.load()) m_interrupt = reason;
    }

    bool AtSwitch() const { return m_decks.AtArmedEnd(); }  // from Apple's threads too
    void KeepOwnEnd() {
        std::unique_lock<std::mutex> guard(m_deckLock, std::try_to_lock);
        if (guard) m_decks.KeepOwnEnd();
    }
    double SwitchEndOf(const void* item) const { return m_decks.SwitchEndOf(item); }  // any thread

    // From Apple's threads, after the user sought, skipped or changed the queue: a switch kept by a failed mix is taken
    // back. Like Interrupt, it never waits for the mix thread: with the decks busy (a new plan), that plan's own
    // switch replaces the kept one anyway.
    void UserMoved(bool skipped) {
        std::unique_lock<std::mutex> guard(m_deckLock, std::try_to_lock);
        if (guard.owns_lock()) m_decks.UndoKeptSwitch(skipped);
    }

    // Apple's queue let go of `item` (`current`: the item it played just before). Only the mix's own songs end it: a
    // later one, or the old song once the next one plays, takes nothing from it.
    void Removed(const void* item, const void* current) {
        if (!m_running.load()) return;
        using Role = AvcfDecks::Role;
        const Role role = m_decks.RoleOf(item, current);
        static constexpr const char* kNames[] = {"the next song", "the song playing", "the song mixed out",
                                                 "a later song"};
        Note(std::string("AutoMix: Apple's queue let go of ") + kNames[static_cast<int>(role)]);
        if (role == Role::Next || role == Role::Playing) Interrupt("the queue changed");
    }

private:
    static void Report(const automix::Status& status, const std::string& versions) {
        std::string line = "AutoMix: " + std::string(automix::PhaseName(status.phase));
        if (status.phase == automix::Phase::Ready && !std::isnan(status.leadSeconds)) {
            line += ", second player " + detail::Fixed(status.leadSeconds, 2) + " s ahead after " +
                    std::to_string(status.seeks) + " seek(s)";
        }
        const bool measured = status.phase == automix::Phase::Ready || status.phase == automix::Phase::TakingOver ||
                              status.phase == automix::Phase::Failed;
        if (measured && !std::isnan(status.copyErrorDb)) {
            line += ", its copy within " + detail::Fixed(status.copyErrorDb, 1) + " dB of Apple's";
        }
        if (status.phase == automix::Phase::Done || status.phase == automix::Phase::Failed) {
            if (!std::isnan(status.switchLagMs)) {
                line += ", next song " + detail::Fixed(status.switchLagMs, 2) + " ms behind its point";
            }
            if (!std::isnan(status.driftMs)) {
                line += ", heard " + detail::Fixed(status.driftMs, 1) + " ms later than the deck counted";
            }
            if (g_feed.start.load() != 0) {
                line += ", the old song's stream fed within " +
                        detail::Fixed((g_feed.latest.load() - g_feed.earliest.load()) * 1000, 1) + " ms";
            }
            if (g_feed.quiet.load() && g_feed.rate.load() > 0) {
                line += ", " + detail::Fixed(static_cast<double>(g_feed.quietFrames.load()) / g_feed.rate.load(), 2) +
                        " s of its stream once paused or slowed";
            }
        }
        const bool settled = status.phase == automix::Phase::Ready || status.phase == automix::Phase::Failed;
        if (settled && !versions.empty()) line += ", " + versions;
        // A second player whose copy slides away from Apple's sound follows a clock of its own (issue #15).
        if (const std::int64_t followed = g_deck.FramesFollowed(); settled && followed != 0) {
            line += ", its copy slid " + std::to_string(followed) + " frame(s) since it was found, and the deck followed";
        }
        if (!status.reason.empty()) {
            // Why the copy was not measured tells a lost place from a second player short of sound (issue #15).
            const std::string why = status.reason == automix::kUncheckedCopy ? g_deck.Unmeasured() : std::string();
            line += " (" + status.reason + (why.empty() ? "" : ": " + why) + ")";
        }
        if (status.cutOnPlan) line += ", the song fades out to Apple's cut, the next one from its start";
        Note(line);
    }

    // Tells the interface whether the mix shows on Apple's progress line (automix::MixShown, src/win/theme/mix_glow.cpp).
    static void ShareHeard(bool shown) {
        audio::SharedAudio* block = SharedAudioBlock();
        if (!block) return;
        if (!shown) {
            if (block->mixHeardSinceMs.load() != 0) block->mixHeardSinceMs.store(0);
            return;
        }
        int64_t idle = 0;
        block->mixHeardSinceMs.compare_exchange_strong(idle, SharedAudioNowMs());
    }

    // One thread while a plan is alive, gone once the session rests.
    void Wake() {
        bool expected = false;
        if (!m_running.compare_exchange_strong(expected, true)) return;
        std::thread([this] {
            automix::Phase last = automix::Phase::Idle;
            bool mixed = false;
            while (true) {
                if (const char* reason = m_interrupt.exchange(nullptr)) m_session.Cancel(reason, true);
                if (PlaybackRate() != 1.0) m_session.Cancel("Apple's player changed its speed", true);
                std::string versions;
                {
                    std::lock_guard<std::mutex> guard(m_deckLock);
                    m_session.Tick(SteadySeconds());
                    if (m_session.GetStatus().phase != last) versions = m_decks.LastVersions();
                }
                automix::Status status = m_session.GetStatus();
                if (status.phase != last) {
                    last = status.phase;
                    Report(status, versions);
                }
                mixed = mixed || status.phase == automix::Phase::Mixing;
                ShareHeard(automix::MixShown(status, mixed));
                if (!m_session.Active()) break;
                std::this_thread::sleep_for(std::chrono::duration<double>(m_session.TickInterval()));
            }
            {
                // Once more after a short while: a volume Apple set while the mix ended may carry the mix's share.
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                std::lock_guard<std::mutex> guard(m_deckLock);
                if (!m_session.Active()) m_decks.SetGains({});
            }
            ShareHeard(false);
            m_running = false;
            m_interrupt = nullptr;
            // A plan taken while the thread was leaving would wait forever: look once more.
            if (m_session.Active()) Wake();
        }).detach();
    }

    AvcfDecks m_decks;
    static_assert(detail::kTailStreamSlots > automix::MixSession::kMaxSeeks, "a stream at the start and at each seek");
    automix::MixSession m_session{m_decks};
    std::mutex m_deckLock;  // Schedule and the thread both use the decks
    std::atomic<bool> m_running{false};
    std::atomic<const char*> m_interrupt{nullptr};  // a reason in static storage, from Apple's threads
    std::atomic<std::uint64_t> m_plans{0};
};

WinAutoMix& Instance() {
    static WinAutoMix* instance = new WinAutoMix();  // lives as long as the process: hooks may call it at exit
    return *instance;
}

// ---- Apple's calls: the queue player once, then what ends a mix in progress

using Generic_t = void*(__cdecl*)(void*, void*, void*, void*, void*, void*, void*, void*);
using SetRate_t = void(__cdecl*)(void*, float);
using Seek_t = void(__cdecl*)(void*, CMTime);

void StereoForNewQueue(void* player);

Generic_t g_createQueue = nullptr;
void* __cdecl CreateQueue_Hook(void* a, void* b, void* options, void* notify, void* e, void* f, void* g, void* h) {
    void* player = g_createQueue(a, b, options, notify, e, f, g, h);
    if (player) {
        // Apple's options dictionary is a temporary: the second player is made with it later, so it is kept. The
        // notification queue is a dispatch queue, not a CoreFoundation object (CFRetain on it crashes in objc.dll);
        // Apple keeps it for the life of the process.
        // shortcut: a second queue player would leave the first one and its options retained (one per process seen
        // so far); release them under the deck lock, with State() taking it too, if Apple ever makes several.
        if (options) A().retain(options);
        A().retain(player);
        g_options = options;
        g_notify = notify;
        g_queue = player;
        StereoForNewQueue(player);
    }
    return player;
}

// Apple restores its last session when the agent starts, sometimes before the kernel is in: its queue player is then
// made unseen. It is found by the first of Apple's calls on it (`by`): its reads (`onlyFirst`: while none is known), or
// its controls, which take the place of the one known. Songs left to play on send no control (issue #17).
void Adopt(void* player, const char* by, bool onlyFirst = false) {
    void* known = g_queue.load();
    if (!player || player == known || (onlyFirst && known) || !A().typeOf || !A().queueType) return;
    if (A().typeOf(player) != A().queueType()) return;
    A().retain(player);  // kept like one seen made, for the life of the process
    if (!g_queue.compare_exchange_strong(known, player)) {
        A().release(player);  // another of Apple's threads found it first
        return;
    }
    detail::FollowPlayerIfNone(player);  // the leveler, which follows the player Apple sets a volume on
    Note(std::string("AutoMix: Apple's queue player found by ") + by + " (made before the hooks)");
}

SetRate_t g_setRate = nullptr;

// Through the original: the hook would take the second player for Apple's.
bool SetGhostRate(void* player, float rate) {
    if (!g_setRate) return false;
    g_setRate(player, rate);
    return true;
}

void __cdecl SetRate_Hook(void* player, float rate) {
    Adopt(player, "AVCFPlayerSetRate");
    const bool apples = player == g_queue.load();
    if (apples && rate != 0.0f) {
        detail::SingPlays();
        detail::SpeedPlayerPlays();
    }
    g_setRate(player, detail::SpeedFor(rate));  // the speed asked for (player_rate.cpp), which this hook also serves
    if (apples && rate == 0.0f) {
        Instance().Interrupt("paused");
        detail::SingPaused();
        detail::SpeedPlayerPauses();
    }
}

// Sing works on Apple's stereo stream, which a Dolby Atmos song lacks: while Sing is on, Apple's player is asked to
// prefer stereo, and gets its own choice back (or the one it made meanwhile) when Sing lets go. The choice only changes
// where no song plays yet: under a song playing or loading in Dolby Atmos, even paused, Apple's player goes silent
// with its clock three to four times too fast, song after song.
using SetStrategy_t = void(__cdecl*)(void*, const void*);
SetStrategy_t g_setStrategy = nullptr;

void __cdecl SetStrategy_Hook(void* player, const void* strategy) {
    if (player == g_queue.load()) {
        std::lock_guard lock(g_strategyLock);
        if (g_stereoHeld) {
            if (strategy) A().retain(strategy);
            if (g_appleStrategy) A().release(g_appleStrategy);
            g_appleStrategy = strategy;
            return;
        }
    }
    g_setStrategy(player, strategy);
    ForgetAtmos();
}

bool StrategyUsable() {
    // Without the hook Apple would set its own choice again at the next song.
    return A().ready && g_setStrategy && A().setStrategy && A().copyStrategy && A().preferStereo;
}

// Apple's queue player asked for stereo versions, or given its own choice back; true when that changed.
bool ApplyStereo(bool hold) {
    void* queue = g_queue.load();
    if (!queue || !StrategyUsable()) return false;
    {
        std::lock_guard lock(g_strategyLock);
        if (g_stereoHeld == hold) return false;
    }
    // Apple's player is only called outside the lock, which its own thread takes in SetStrategy_Hook.
    const void* current = hold ? A().copyStrategy(queue) : nullptr;  // a copy: already retained
    const void* apply = nullptr;
    const void* drop = current;
    {
        std::lock_guard lock(g_strategyLock);
        if (g_stereoHeld != hold) {
            g_stereoHeld = hold;
            drop = g_appleStrategy;
            if (hold) {
                g_appleStrategy = current;
                apply = A().preferStereo;
            } else {
                // Apple's own, or the one it sets as a song starts (seen on 16/11/2026) when it had none.
                apply = g_appleStrategy ? g_appleStrategy : A().matchDevice;
                g_appleStrategy = nullptr;
            }
        }
    }
    if (apply) A().setStrategy(queue, apply);
    if (drop) A().release(drop);  // after the call: `apply` may be it
    ForgetAtmos();
    if (!apply) return false;
    std::string who;
    for (const auto& [wants, name] : {std::pair{g_singWantsStereo.load(), "Sing"}, std::pair{g_mixWantsStereo.load(), "AutoMix"},
                                      std::pair{g_speedWantsStereo.load(), "The speed"},
                                      std::pair{g_outputWantsStereo.load(), "The output"}}) {
        if (wants) who += (who.empty() ? "" : " and ") + std::string(name);
    }
    if (who.empty()) who = "Ampify";
    Note(hold ? who + ": Apple's player asked for the songs' stereo versions"
              : std::string("Apple's player back on its own choice, Dolby Atmos included"));
    return true;
}

// A queue Apple just made has nothing playing yet: it starts with Sing's wish, and none of Apple's choice is held.
void StereoForNewQueue(void* player) {
    if (!StrategyUsable()) return;
    const bool want = g_stereoWanted.load();
    const void* drop = nullptr;
    {
        std::lock_guard lock(g_strategyLock);
        if (!want && !g_stereoHeld) return;
        g_stereoHeld = want;
        drop = g_appleStrategy;
        g_appleStrategy = nullptr;
    }
    if (drop) A().release(drop);
    if (want) A().setStrategy(player, A().preferStereo);
}

// Whether a song after the one playing already has its tracks, in Dolby Atmos: Apple loads the next one a while
// before its turn, and a change to stereo under it is the change under a song in Atmos.
bool WaitsInAtmos(void* queue) {
    Ref items(A().copyItems(queue));
    const long long count = items ? A().arrayCount(items.get()) : 0;
    for (long long i = 1; i < count; i++) {
        if (InAtmos(const_cast<void*>(A().arrayAt(items.get(), i))).value_or(false)) return true;
    }
    return false;
}

// Sing's thread and AutoMix's script both ask: one at a time, so the last word is what both want now.
std::mutex g_wishLock;
constexpr auto kQueueLookEvery = std::chrono::seconds(1);  // WaitsInAtmos, while stereo waits for the queue

void HoldStereo() {
    std::lock_guard wish(g_wishLock);
    const bool want = g_singWantsStereo.load() || g_mixWantsStereo.load() || g_speedWantsStereo.load() ||
                      g_outputWantsStereo.load();
    g_stereoWanted = want;
    if (!want) ForgetAtmos();  // nobody asks: the song is not kept alive for it
    {
        std::lock_guard lock(g_strategyLock);
        if (g_stereoHeld == want) return;
    }
    void* queue = g_queue.load();
    if (!queue || !A().ready) return;  // StereoForNewQueue
    // Apple's own choice back at once: a song going from stereo to Dolby Atmos under way does it well (17/11/2026).
    // Not during a mix: the stream it then opens would be taken for the second player's, and silenced. Sing's thread
    // asks again all the time, so it is given back once the mix is over.
    if (!want) {
        if (!g_deckOpen.load()) ApplyStereo(false);
        return;
    }
    // Asked for at once only while the song there is known to be in stereo, or there is none, and no song waiting is
    // already loaded in Dolby Atmos: the next one then played silent, its lyrics racing (29/11/2026).
    Ref item(A().copyCurrentItem(queue));
    if (item && InAtmosRemembered(item.item()) != std::optional<bool>(false)) return;
    // Each queued song's formats go through CoreFoundation: the answer is kept a second, not worked out again at each
    // of Sing's requests. Only the answer: AutoMix asks once, and must not be dropped for a look made just before.
    static bool waitsInAtmos = false;
    static std::chrono::steady_clock::time_point lookedAt{};
    if (const auto now = std::chrono::steady_clock::now(); now - lookedAt >= kQueueLookEvery) {
        waitsInAtmos = WaitsInAtmos(queue);
        lookedAt = now;
    }
    if (waitsInAtmos) return;
    ApplyStereo(true);
}

Seek_t g_seekPlayer = nullptr;
// Apple's player makes a new stream when it seeks: while a mix expects the second player's, that one is Apple's.
void AppleSeeks(const void* song) {
    if (g_deckOpen.load()) detail::ExpectTailStreams(false);
    detail::SpeedPlayerSeeks(song);
}

void __cdecl SeekPlayer_Hook(void* player, CMTime time) {
    Adopt(player, "AVCFPlayerSeekToTime");
    if (player == g_queue.load()) AppleSeeks(nullptr);
    g_seekPlayer(player, time);
    if (player == g_queue.load()) {
        Instance().Interrupt("moved in the song");
        Instance().UserMoved(false);
        detail::SingSeeked();
    }
}

Seek_t g_seekItem = nullptr;
// Whether `item` is the song Apple's queue plays: a seek of a song still waiting in the queue moves nothing heard.
bool PlaysNow(void* item) {
    void* queue = g_queue.load();
    if (!queue || !item || !A().ready) return true;  // unknown: taken as a move in the song heard, as before
    Ref current(A().copyCurrentItem(queue));
    return !current || current.item() == item;
}

void __cdecl SeekItem_Hook(void* item, CMTime time) {
    AppleSeeks(item);
    g_seekItem(item, time);
    Instance().Interrupt("moved in the song");
    if (PlaysNow(item)) {
        detail::SingSeeked();
        Instance().UserMoved(false);
    }
}

// The other ways Apple's agent imports to seek an item (16/11/2026): its scrubber uses ...WithTolerance.
Generic_t g_seekItemTolerance = nullptr;
Generic_t g_seekItemCallback = nullptr;
Generic_t g_seekItemToleranceOnly = nullptr;

void* AppleSeekedWith(Generic_t original, void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    AppleSeeks(a);  // the item
    void* result = original(a, b, c, d, e, f, g, h);
    Instance().Interrupt("moved in the song");
    if (PlaysNow(a)) {
        detail::SingSeeked();
        Instance().UserMoved(false);
    }
    return result;
}

void* __cdecl SeekItemTolerance_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    return AppleSeekedWith(g_seekItemTolerance, a, b, c, d, e, f, g, h);
}

void* __cdecl SeekItemCallback_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    return AppleSeekedWith(g_seekItemCallback, a, b, c, d, e, f, g, h);
}

void* __cdecl SeekItemToleranceOnly_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    return AppleSeekedWith(g_seekItemToleranceOnly, a, b, c, d, e, f, g, h);
}

// Sing's studio mode: Apple's player reads its time that much earlier, so its lyrics and position follow the sound
// Sing holds back; and those of a song that came to its own speed in a mix (GlideClock). Ampify's own reads go through
// A(), the unhooked functions: SongTime takes off only the second, which is no part of the song's time.
std::atomic<double> g_clockHold{0};
using ItemTime_t = CMTime(__cdecl*)(void*);
ItemTime_t g_itemTime = nullptr;
CMTime __cdecl ItemTime_Hook(void* item) {
    CMTime time = g_itemTime(item);
    const double hold = g_clockHold.load(std::memory_order_relaxed) + detail::GlideClockAhead(item);
    if (hold != 0 && (time.flags & kTimeValid) && time.timescale > 0) {
        const auto back = static_cast<std::int64_t>(std::llround(hold * time.timescale));
        time.value = time.value > back ? time.value - back : 0;
    }
    return time;
}

// What Apple's agent reads of its player and queue as songs play and load: the player made before the hooks is found
// by them. Only found: these are passed on untouched.
using CopyCurrentItem_t = void*(__cdecl*)(void*);
CopyCurrentItem_t g_copyCurrentItem = nullptr;
void* __cdecl CopyCurrentItem_Hook(void* player) {
    Adopt(player, "AVCFPlayerCopyCurrentItem", true);
    return g_copyCurrentItem(player);
}

using GetRate_t = float(__cdecl*)(void*);
GetRate_t g_getRate = nullptr;
float __cdecl GetRate_Hook(void* player) {
    Adopt(player, "AVCFPlayerGetRate", true);
    return g_getRate(player);
}

GetRate_t g_getVolume = nullptr;  // the same shape: a float of the player
float __cdecl GetVolume_Hook(void* player) {
    Adopt(player, "AVCFPlayerGetVolume", true);
    return g_getVolume(player);
}

Generic_t g_getStatus = nullptr;
void* __cdecl GetStatus_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFPlayerGetStatus", true);
    return g_getStatus(a, b, c, d, e, f, g, h);
}

Generic_t g_isMuted = nullptr;
void* __cdecl IsMuted_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFPlayerIsMuted", true);
    return g_isMuted(a, b, c, d, e, f, g, h);
}

Generic_t g_canInsert = nullptr;
void* __cdecl CanInsert_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFQueuePlayerCanInsertItem", true);  // `a` is the queue player
    return g_canInsert(a, b, c, d, e, f, g, h);
}

Generic_t g_insert = nullptr;
void* __cdecl Insert_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFQueuePlayerInsertItem", true);  // `a` is the queue player
    return g_insert(a, b, c, d, e, f, g, h);
}

Generic_t g_advance = nullptr;
void* __cdecl Advance_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFQueuePlayerAdvanceToNextItem");  // `a` is the queue player
    if (Instance().AtSwitch()) {
        Note("AutoMix: Apple's queue moved on by itself at the switch");
        return g_advance(a, b, c, d, e, f, g, h);
    }
    AppleSeeks(nullptr);
    void* result = g_advance(a, b, c, d, e, f, g, h);
    Instance().Interrupt("skipped");
    Instance().UserMoved(true);
    detail::SingSeeked();
    return result;
}

// Removing the song that plays moves the queue to another one, as a skip does: what Sing holds is of the old song.
Generic_t g_remove = nullptr;
void* __cdecl Remove_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFQueuePlayerRemoveItem");  // `a` is the queue player
    const void* current = detail::CurrentSong();
    const bool playing = b && current == b;  // `b` is the item
    // Apple's agent can also take the old song out of the queue right at the end a mix gave it (seen 01/12/2026, a
    // second after the switch, which ended that mix): the queue moved on by itself, as with its advance above.
    const bool atSwitch = playing && Instance().AtSwitch();
    void* result = g_remove(a, b, c, d, e, f, g, h);
    if (atSwitch) {
        Note("AutoMix: Apple's queue let go of the old song at the switch");
    } else {
        Instance().Removed(b, current);
        if (playing) Instance().UserMoved(true);
    }
    if (playing) detail::SingSeeked();
    return result;
}

Generic_t g_removeAll = nullptr;
void* __cdecl RemoveAll_Hook(void* a, void* b, void* c, void* d, void* e, void* f, void* g, void* h) {
    Adopt(a, "AVCFQueuePlayerRemoveAllItems");  // `a` is the queue player
    void* result = g_removeAll(a, b, c, d, e, f, g, h);
    Instance().Interrupt("the queue changed");
    Instance().UserMoved(true);
    detail::SingSeeked();
    return result;
}

// ---- Spatial probe (hooks_detail.hpp): atmos-probe.txt in the kit asks for it. "edges" writes when each stream starts
// to sound and goes quiet; "ghost default", "ghost match" or "ghost stereo" plays the current song on a second player for
// a few seconds, with that multichannel strategy, its sound silenced, to see what stream it makes beside Apple's.

constexpr double kProbeLeadSeconds = 3.0;   // the second player that far ahead of Apple's, as in a mix
constexpr double kProbeSeconds = 12.0;
constexpr double kProbeRoomSeconds = 30.0;  // left in the song: Apple's next stream must not come meanwhile

void ProbeGhost(const std::string& strategy) {
    void* queue = g_queue.load();
    if (!A().ready || !queue || detail::AutoMixOpen()) {
        Note("probe: no second player now (no queue, or a mix under way)");
        return;
    }
    Ref current(A().copyCurrentItem(queue));
    const std::optional<double> at = current ? ToSeconds(A().itemTime(current.item())) : std::nullopt;
    const double length = current ? DurationOf(current.item()) : 0.0;
    void* asset = current ? A().itemAsset(current.item()) : nullptr;
    const std::wstring endpoint = DefaultEndpoint();
    void* notify = NotifyQueue();
    if (!asset || !at || length - *at < kProbeRoomSeconds || endpoint.empty() || !notify) {
        Note("probe: no second player now (no song, or too near its end)");
        return;
    }
    const std::optional<bool> atmos = InAtmos(current.item());
    Note("probe: second player, strategy " + strategy + ", on " + NameOf(current.item()) + " (" +
         (atmos ? (*atmos ? "Dolby Atmos" : "stereo") : "format unknown") + " for Apple)");
    void* item = A().createItem(nullptr, asset, notify);
    if (!item) return;
    if (A().variantPrefs && A().setVariantPrefs) A().setVariantPrefs(item, A().variantPrefs(current.item()));
    void* player = A().createPlayer(nullptr, item, OptionsLikeApples(), notify);
    if (!player) {
        A().release(item);
        return;
    }
    Ref uid(A().makeString(nullptr, endpoint.c_str(), static_cast<long long>(endpoint.size())));
    A().setDevice(player, uid.get());
    if (A().setStrategy && strategy == "match" && A().matchDevice) A().setStrategy(player, A().matchDevice);
    if (A().setStrategy && strategy == "stereo" && A().preferStereo) A().setStrategy(player, A().preferStereo);
    A().setVolume(player, 0.0f);
    detail::SpatialProbe(true);
    detail::ExpectGhostSpatial(true);
    detail::ExpectTailStreams(true);  // a stereo stream of its own goes to the deck, which is closed: silent
    A().play(player);
    SeekItemExactly(item, *at + kProbeLeadSeconds);
    std::this_thread::sleep_for(std::chrono::duration<double>(kProbeSeconds));
    const std::optional<bool> ghostAtmos = InAtmos(item);
    Note("probe: the second player plays " +
         std::string(ghostAtmos ? (*ghostAtmos ? "Dolby Atmos" : "stereo") : "an unknown format") + ", at " +
         detail::Fixed(ToSeconds(A().itemTime(item)).value_or(-1), 2) + " s");
    A().pause(player);
    A().release(player);
    A().release(item);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (detail::AutoMixOpen()) return;  // a mix began meanwhile: the second player's streams are its own now
    detail::ExpectTailStreams(false);
    detail::ForgetTailStreams();
    detail::ExpectGhostSpatial(false);
    Note("probe: second player gone");
}

void StartProbeWatch() {
    std::thread([] {
        const std::filesystem::path file = KitDirectory() / "atmos-probe.txt";
        std::filesystem::file_time_type handled{};
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            std::error_code error;
            if (!std::filesystem::exists(file, error)) {
                detail::SpatialProbe(false);
                continue;
            }
            std::ifstream in(file);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            detail::SpatialProbe(text.find("edges") != std::string::npos);
            const auto written = std::filesystem::last_write_time(file, error);
            const size_t ghost = text.find("ghost ");
            if (error || ghost == std::string::npos || written == handled) continue;
            handled = written;
            std::string strategy = text.substr(ghost + 6);
            strategy = strategy.substr(0, strategy.find_first_of(" \r\n"));
            ProbeGhost(strategy);
        }
    }).detach();
}

template <typename Fn>
size_t Hook(const char* function, Fn replacement, Fn& original) {
    return HookImportFromNowOn(kPlayerDllName.data(), function, AddressOf(replacement),
                               reinterpret_cast<void**>(&original));
}

}  // namespace

AutoMixHost& AutoMix() { return Instance(); }

void ShareSongBits(audio::SharedAudio& block) {
    constexpr auto kLookEvery = std::chrono::seconds(1);
    constexpr auto kReadAgain = std::chrono::seconds(5);  // the same song may go on in another version of it
    static const void* read = nullptr;  // the item last read, only to compare
    static std::chrono::steady_clock::time_point lookedAt, readAt;
    const auto now = std::chrono::steady_clock::now();
    if (now - lookedAt < kLookEvery) return;
    lookedAt = now;
    void* queue = g_queue.load();
    if (!A().ready || !queue) return;
    Ref item(A().copyCurrentItem(queue));
    if (item && item.get() == read && now - readAt < kReadAgain) return;
    const std::vector<std::string> formats =
        item ? TrackDescriptions(item.item()).value_or(std::vector<std::string>{}) : std::vector<std::string>{};
    // Its tracks come before their formats: until the sound's is there, looked at again in a second. What the block says
    // stays: it is tied to its song.
    if (atmos::ClassifyDescriptions(formats) == atmos::TrackKind::Unknown) return;
    read = item.get();
    readAt = now;
    int bits = 0;
    for (const std::string& format : formats) bits = std::max(bits, atmos::BitDepthFromDescription(format));
    audio::WriteSongBits(block, bits ? IdentityOf(item.item()).catalogId : std::string(), bits);
}

namespace detail {

void StartAutoMixWatch() {
    if (!A().ready) {
        Note("AutoMix: a function of AVFoundationCF is missing, AutoMix stays off");
        return;
    }
    WatchSoundEffects();
    size_t clock = Hook("AVCFPlayerItemGetCurrentTime", &ItemTime_Hook, g_itemTime);
    if (clock == 0) Note("Sing: Apple's player time not followed, the studio mode's lyrics would run ahead");
    size_t queue = Hook("AVCFQueuePlayerCreateWithPlayerItemsAndOptions", &CreateQueue_Hook, g_createQueue);
    Hook("AVCFPlayerSetMultichannelAudioStrategy", &SetStrategy_Hook, g_setStrategy);
    size_t watched = Hook("AVCFPlayerSetRate", &SetRate_Hook, g_setRate) +
                     Hook("AVCFPlayerSeekToTime", &SeekPlayer_Hook, g_seekPlayer) +
                     Hook("AVCFPlayerItemSeekToTime", &SeekItem_Hook, g_seekItem) +
                     Hook("AVCFPlayerItemSeekToTimeWithToleranceAndCompletionCallback", &SeekItemTolerance_Hook,
                          g_seekItemTolerance) +
                     Hook("AVCFPlayerItemSeekToTimeWithCompletionCallback", &SeekItemCallback_Hook,
                          g_seekItemCallback) +
                     Hook("AVCFPlayerItemSeekToTimeWithTolerance", &SeekItemToleranceOnly_Hook,
                          g_seekItemToleranceOnly) +
                     Hook("AVCFQueuePlayerAdvanceToNextItem", &Advance_Hook, g_advance) +
                     Hook("AVCFQueuePlayerRemoveItem", &Remove_Hook, g_remove) +
                     Hook("AVCFQueuePlayerRemoveAllItems", &RemoveAll_Hook, g_removeAll);
    size_t reads = Hook("AVCFPlayerCopyCurrentItem", &CopyCurrentItem_Hook, g_copyCurrentItem) +
                   Hook("AVCFPlayerGetRate", &GetRate_Hook, g_getRate) +
                   Hook("AVCFPlayerGetVolume", &GetVolume_Hook, g_getVolume) +
                   Hook("AVCFPlayerGetStatus", &GetStatus_Hook, g_getStatus) +
                   Hook("AVCFPlayerIsMuted", &IsMuted_Hook, g_isMuted) +
                   Hook("AVCFQueuePlayerCanInsertItem", &CanInsert_Hook, g_canInsert) +
                   Hook("AVCFQueuePlayerInsertItem", &Insert_Hook, g_insert);
    Note("AutoMix: queue player followed (" + std::to_string(queue) + " import), " + std::to_string(watched) +
         " import(s) of Apple's controls watched, " + std::to_string(reads) + " of its reads");
    StartProbeWatch();
}

bool AutoMixOpen() { return g_deckOpen.load(std::memory_order_relaxed); }

void AutoMixMain(float* samples, unsigned frames, int rate, std::uint64_t stream, unsigned queued, int channels,
                 std::int64_t empty) {
    g_deck.ProcessMain(samples, frames, rate, {stream, queued, SteadySeconds(), empty}, channels);
}

bool AutoMixTail(float* samples, unsigned frames, int rate, bool silent, std::uint64_t stream, unsigned queued,
                 int channels) {
    // Another of the second player's streams (seen in Dolby Atmos: one of 10 objects beside its 16): silent, and
    // kept out of what the feed counts.
    if (channels != g_deckChannels.load(std::memory_order_relaxed)) {
        const size_t width = static_cast<size_t>(std::max(channels, 0));
        if (samples) std::fill_n(samples, static_cast<size_t>(frames) * width, 0.0f);
        return false;
    }
    const double now = SteadySeconds();
    g_feed.rate.store(rate, std::memory_order_relaxed);
    const bool quiet = g_feed.quiet.load(std::memory_order_relaxed);
    if (quiet) g_feed.quietFrames += frames;
    // Slowed down (SlowGhost), what the second player plays is no longer the song as the
    // deck needs it, and what the deck holds plays out. Paused, its last blocks still are.
    const bool crawling = g_feed.crawling.load(std::memory_order_relaxed);
    const bool heard = g_deck.ProcessTail(samples, frames, rate, silent || crawling, {stream, queued, now}, channels);
    if (!heard) {
        g_feed.live = false;
        return false;
    }
    if (!g_feed.live.exchange(true, std::memory_order_relaxed)) {
        g_feed.start = now;
        g_feed.frames = 0;
        g_feed.earliest = g_feed.latest = 0;
    }
    const double early = now - g_feed.start.load(std::memory_order_relaxed) -
                         static_cast<double>(g_feed.frames.load(std::memory_order_relaxed)) / rate;
    if (early < g_feed.earliest.load(std::memory_order_relaxed)) g_feed.earliest = early;
    if (early > g_feed.latest.load(std::memory_order_relaxed)) g_feed.latest = early;
    g_feed.frames += frames;
    return true;
}

void HoldClockBack(double seconds) { g_clockHold.store(seconds > 0 ? seconds : 0, std::memory_order_relaxed); }

// A seek to where Apple's player is, to the sample: it reads its time again (through ItemTime_Hook) and tells its
// interface, as after any seek.
bool JumpInPlace(double back) {
    void* queue = g_queue.load();
    if (!A().ready || !queue) return false;
    Ref item(A().copyCurrentItem(queue));
    if (!item) return false;
    const std::optional<double> time = SongTime(item.item());
    if (!time) return false;
    const bool mixing = g_deckOpen.load();
    AppleSeeks(item.item());  // after its time was read
    SeekItemExactly(item.item(), std::max(0.0, *time - back));
    if (mixing) {  // as after any move in the song: out of step from here
        Instance().Interrupt("moved in the song");
        Instance().UserMoved(false);
    }
    return true;
}

const void* CurrentSong() {
    void* queue = g_queue.load();
    if (!A().ready || !queue) return nullptr;
    Ref item(A().copyCurrentItem(queue));
    return item.get();  // released here: only its address is kept, to compare
}

int AutoMixTailChannels() { return g_deckChannels.load(std::memory_order_relaxed); }

float AutoMixTailVoice() { return g_deckOpen.load(std::memory_order_relaxed) ? g_deck.TailVoice() : 1.0f; }

double AutoMixTailTime() { return g_deckOpen.load(std::memory_order_relaxed) ? g_deck.TailTime() : -1; }

bool SongPlayingNow(SongNow& out, bool identify) {
    void* queue = g_queue.load();
    if (!A().ready || !queue) return false;
    Ref item(A().copyCurrentItem(queue));
    const std::optional<double> clock = item ? ToSeconds(A().itemTime(item.item())) : std::nullopt;
    if (!clock || !std::isfinite(*clock)) return false;
    const std::optional<double> duration = ToSeconds(A().itemDuration(item.item()));
    const double switchEnd = Instance().SwitchEndOf(item.get());
    double end = duration && std::isfinite(*duration) && *duration > 0 ? *duration : -1;
    if (switchEnd >= 0 && (end < 0 || switchEnd < end)) end = switchEnd;
    out = SongNow{item.get(), *clock - GlideClockAhead(item.get()), *clock, end, {}, {}};
    if (identify) {
        const SongIdentity who = IdentityOf(item.item());
        out.catalogId = who.catalogId;
        out.storefront = who.storefront;
    }
    return true;
}

void KeepOwnEnd() {
    if (A().ready) Instance().KeepOwnEnd();
}

void WantStereo(bool want) {
    g_singWantsStereo = want;
    HoldStereo();
}

void SpeedWantsStereo(bool want) {
    if (g_speedWantsStereo.exchange(want) != want) HoldStereo();
}

void OutputWantsStereo(bool want) {
    if (g_outputWantsStereo.exchange(want) != want) HoldStereo();
    else KeepStereoWish();
}

void KeepStereoWish() {
    if (g_queue.load() && A().ready && StrategyUsable() && g_stereoWanted.load() != StereoHeld()) HoldStereo();
}

}  // namespace detail

}  // namespace ampify::win::audio_hooks
