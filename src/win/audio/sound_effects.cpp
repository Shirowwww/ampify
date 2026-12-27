// Apple's Sound Enhancer and equalizer on AutoMix's second player. They work in one processing tap that Apple Music
// puts on every item of its player, and keep their state by track number, which two items of one song share: with
// Apple's own tap on both, each spoils the other's (-18 then -1.7 dB from Apple's sound, 23/12/2026, issue #5). So the
// second player gets a tap of its own, which runs Apple's code under track numbers of its own.

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../../core/automix/effect_tracks.hpp"
#include "../system/hook.hpp"
#include "hooks_detail.hpp"

namespace ampify::win::audio_hooks::detail {

namespace {

// CoreMedia's processing taps, with the track number that Windows' version adds to the calls Apple documents.
using Init_t = void(__cdecl*)(const void* tap, void* client, void** storage);
using Finalize_t = void(__cdecl*)(const void* tap);
using Prepare_t = void(__cdecl*)(const void* tap, int track, long long maxFrames, const void* format);
using Unprepare_t = void(__cdecl*)(const void* tap, int track);
using Process_t = void(__cdecl*)(const void* tap, int track, long long frames, std::uint32_t flags, void* buffers,
                                 long long* framesOut, std::uint32_t* flagsOut);
struct TapCallbacks {
    int version = 0;
    void* client = nullptr;
    Init_t init = nullptr;
    Finalize_t finalize = nullptr;
    Prepare_t prepare = nullptr;
    Unprepare_t unprepare = nullptr;
    Process_t process = nullptr;
};
using Create_t = int(__cdecl*)(const void* allocator, const TapCallbacks* callbacks, std::uint32_t flags, void** tap);
using Source_t = int(__cdecl*)(const void* tap, int track, long long frames, void* buffers, std::uint32_t* flags,
                               void* range, long long* framesOut);
using Reference_t = const void*(__cdecl*)(const void*);

constexpr int kOwnTracks = 0x40000000;  // set in the numbers of the second player's tracks, far above any of Apple's
constexpr size_t kTapFunctions = 3;     // imported by number: the storage's getter, the creation, the track's sound

Create_t g_create = nullptr;
Source_t g_source = nullptr;
Reference_t g_retain = nullptr;
Reference_t g_release = nullptr;

std::mutex g_lock;
std::map<const void*, void*> g_clients;          // Apple's taps, and what each was made with. Under g_lock
std::map<const void*, const void*> g_borrowed;   // the second player's taps, and Apple's each keeps. Under g_lock
TapCallbacks g_apples;                           // written once, before g_known
std::atomic<bool> g_known{false};
thread_local const void* t_ownTap = nullptr;     // the second player's tap this audio thread is in

// Apple's own tap, watched: a track that lost its effects on a skip gets them back at its next block (EffectTracks).
ampify::automix::EffectTracks g_tracks;

void __cdecl ApplesPrepare(const void* tap, int track, long long maxFrames, const void* format) {
    ampify::automix::EffectSetup setup;
    setup.maxFrames = maxFrames;
    if (format) std::memcpy(setup.format.data(), format, setup.format.size());
    // Noted first: an unprepare on another thread in between would leave a track without effects known as ready.
    if (format) g_tracks.Prepared(tap, track, setup);
    g_apples.prepare(tap, track, maxFrames, format);
}

void __cdecl ApplesUnprepare(const void* tap, int track) {
    g_apples.unprepare(tap, track);
    g_tracks.Unprepared(tap, track);
    RefreshPlayerVolume();  // the song goes on in another track, which Apple's player may leave silent
}

void __cdecl ApplesProcess(const void* tap, int track, long long frames, std::uint32_t flags, void* buffers,
                           long long* framesOut, std::uint32_t* flagsOut) {
    if (const auto lost = g_tracks.TakeLost(tap, track)) {
        g_apples.prepare(tap, track, lost->maxFrames, lost->format.data());
        Note("Sound effects: put back on a song that Apple Music had left without them");
    }
    g_apples.process(tap, track, frames, flags, buffers, framesOut, flagsOut);
}

int __cdecl Create_Hook(const void* allocator, const TapCallbacks* callbacks, std::uint32_t flags, void** tap) {
    if (!callbacks || callbacks->version != 0 || !callbacks->client || !callbacks->init || !callbacks->finalize ||
        !callbacks->prepare || !callbacks->unprepare || !callbacks->process) {
        return g_create(allocator, callbacks, flags, tap);
    }
    {
        std::lock_guard<std::mutex> guard(g_lock);
        if (!g_known) {
            g_apples = *callbacks;
            g_known = true;
        }
    }
    if (callbacks->process != g_apples.process || callbacks->prepare != g_apples.prepare ||
        callbacks->unprepare != g_apples.unprepare) {
        return g_create(allocator, callbacks, flags, tap);
    }
    TapCallbacks watched = *callbacks;
    watched.prepare = &ApplesPrepare;
    watched.unprepare = &ApplesUnprepare;
    watched.process = &ApplesProcess;
    const int error = g_create(allocator, &watched, flags, tap);
    if (error != 0 || !tap || !*tap) return error;
    std::lock_guard<std::mutex> guard(g_lock);
    g_clients[*tap] = callbacks->client;
    return error;
}

// Apple's code asks its own tap for the sound of a track: that of the second player is in the tap being run.
int __cdecl Source_Hook(const void* tap, int track, long long frames, void* buffers, std::uint32_t* flags, void* range,
                        long long* framesOut) {
    if (t_ownTap && (track & kOwnTracks)) {
        return g_source(t_ownTap, track & ~kOwnTracks, frames, buffers, flags, range, framesOut);
    }
    return g_source(tap, track, frames, buffers, flags, range, framesOut);
}

// The second player's tap. Its storage is Apple's: that is where Apple's code finds the effects.
void __cdecl OwnInit(const void*, void* client, void** storage) { *storage = client; }

void __cdecl OwnFinalize(const void* tap) {
    const void* apples = nullptr;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        auto found = g_borrowed.find(tap);
        if (found == g_borrowed.end()) return;
        apples = found->second;
        g_borrowed.erase(found);
    }
    g_release(apples);
}

void __cdecl OwnPrepare(const void* tap, int track, long long maxFrames, const void* format) {
    g_apples.prepare(tap, track | kOwnTracks, maxFrames, format);
}

void __cdecl OwnUnprepare(const void* tap, int track) { g_apples.unprepare(tap, track | kOwnTracks); }

void __cdecl OwnProcess(const void* tap, int track, long long frames, std::uint32_t flags, void* buffers,
                        long long* framesOut, std::uint32_t* flagsOut) {
    t_ownTap = tap;
    g_apples.process(tap, track | kOwnTracks, frames, flags, buffers, framesOut, flagsOut);
    t_ownTap = nullptr;
}

}  // namespace

void WatchSoundEffects() {
    HMODULE media = GetModuleHandleW(L"CoreMedia.dll");
    HMODULE foundation = GetModuleHandleW(L"CoreFoundation.dll");
    HMODULE program = GetModuleHandleW(nullptr);
    if (!media || !foundation) return;
    g_retain = FromAddress<Reference_t>(reinterpret_cast<void*>(GetProcAddress(foundation, "CFRetain")));
    g_release = FromAddress<Reference_t>(reinterpret_cast<void*>(GetProcAddress(foundation, "CFRelease")));
    // The three functions have no name, and their numbers change with each version. They lie among the taps' named
    // ones, in this order since 1.1795: any other count is another version's, left alone.
    void* first = reinterpret_cast<void*>(GetProcAddress(media, "MTAudioProcessingTapCreate"));
    void* last = reinterpret_cast<void*>(GetProcAddress(media, "MTAudioProcessingTapGetTypeID"));
    std::vector<void*> found = ImportedByNumber(program, "CoreMedia.dll");
    std::erase_if(found, [&](void* address) { return address < first || address > last; });
    std::sort(found.begin(), found.end());
    if (!first || !last || !g_retain || !g_release || found.size() != kTapFunctions) {
        Note("AutoMix: Apple's sound effects not followed (" + std::to_string(found.size()) +
             " tap function(s) found), mixes need the Sound Enhancer and the equalizer off");
        return;
    }
    g_source = FromAddress<Source_t>(found[2]);
    if (!HookImportByAddress(program, "CoreMedia.dll", found[2], AddressOf(&Source_Hook),
                             reinterpret_cast<void**>(&g_source)) ||
        !HookImportByAddress(program, "CoreMedia.dll", found[1], AddressOf(&Create_Hook),
                             reinterpret_cast<void**>(&g_create))) {
        Note("AutoMix: Apple's sound effects not followed, their imports could not be replaced");
    }
}

const void* CreateEffectsTap(const void* apples) {
    TapCallbacks own;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        auto client = g_clients.find(apples);
        if (!g_known || client == g_clients.end()) return nullptr;
        own.client = client->second;
    }
    own.init = &OwnInit;
    own.finalize = &OwnFinalize;
    own.prepare = &OwnPrepare;
    own.unprepare = &OwnUnprepare;
    own.process = &OwnProcess;
    g_retain(apples);  // its effects live as long as it does
    void* tap = nullptr;
    if (g_create(nullptr, &own, 1, &tap) != 0 || !tap) {
        g_release(apples);
        return nullptr;
    }
    std::lock_guard<std::mutex> guard(g_lock);
    g_borrowed[tap] = apples;
    return tap;
}

}  // namespace ampify::win::audio_hooks::detail
