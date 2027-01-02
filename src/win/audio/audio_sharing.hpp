#pragma once

// The shared block of src/core/audio/audio_share.hpp between AMPLibraryAgent.exe and AppleMusic.exe: a named file
// mapping of this Windows session ("Local\"), made by whichever process comes first.
//
// In AMPLibraryAgent.exe, StartAudioSharing publishes the volume and the loudness, and the analysis frames while the
// interface asks for them. In AppleMusic.exe, InterfaceAudio() reads them: it is the AudioHost of that process, so the
// extensions of the interface and the themes' `content: bars(n)` see the sound too. The equalizer stays in the engine.

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>

#include "../../core/audio/audio_engine.hpp"
#include "../../core/audio/audio_share.hpp"
#include "../../core/audio/sing_host.hpp"
#include "../../core/base/journal.hpp"

namespace ampify::win {

// The block, mapped once per process. Null when Windows refused the mapping.
audio::SharedAudio* SharedAudioBlock();
int64_t SharedAudioNowMs();  // GetTickCount64: the clock both processes share
double SharedPlaybackRate();  // the speed the engine applied to Apple's player (Ampify.player.setRate), 1 until then
bool SharedPitchFollowsRate();  // whether the engine lets the pitch follow that speed, false until then
int SharedSongBits(const std::string& catalogId);  // of the song the engine plays, 0 for any other or when not known

// AMPLibraryAgent.exe: a thread that writes the status every 100 ms and the frames while they are wanted. Once only.
// startSound runs on a thread of its own the first time something needs the sound (the interface, AutoMix, a gain, the
// equalizer): it puts the sample hooks in place when nothing else did (the leveler off). False: tried again later.
void StartAudioSharing(audio::AudioEngine& engine, Journal& journal, std::function<bool()> startSound);

// AppleMusic.exe: Ampify.audio from the shared block. Frames reach the sinks from a thread of this host, at most 20 a
// second, and only while the music plays. The equalizer is the engine's: here it has no bands.
class SharedAudioHost final : public AudioHost {
public:
    AudioReach Reach() const override { return AudioReach::AnalysisOnly; }
    void SubscribeFrames(const std::string& elementId, FrameSink sink) override;
    AudioAnalysisResult Analyze(const std::string& elementId) override;
    LoudnessReading Loudness() override;
    std::optional<double> PlayerVolume() override;
    std::vector<EqBandState> EqBands() override { return {}; }
    bool SetEqBand(const std::string&, size_t, double) override { return false; }
    void Release(const std::string& elementId) override;

private:
    void Poll();  // the delivery thread: runs while a sink is subscribed

    std::mutex m_lock;
    std::map<std::string, FrameSink> m_sinks;
    bool m_polling = false;
    uint64_t m_delivered = 0;
};

// The host of this process. Never destroyed, like ProcessAudio(): its thread may run while the process exits.
SharedAudioHost& InterfaceAudio();

// Sing, in both processes: Ampify.audio.sing writes the request and reads the status through the shared block. The
// engine's own side (reading the request, writing the status) uses audio::ReadSingRequest and WriteSingStatus.
class SharedSingHost final : public SingHost {
public:
    bool Set(audio::SingMode mode, double voice, audio::SingModel model, double music,
             audio::SingEngine engine) override;
    std::optional<audio::SingRequest> Request() override;
    std::optional<audio::SingStatus> Status() override;
    std::optional<Pack> PackFor(audio::SingModel model, audio::SingEngine engine) override;

private:
    struct PackSeen {
        std::chrono::steady_clock::time_point lookedAt;   // its files read
        std::chrono::steady_clock::time_point stampedAt;  // the folder's write time read
        std::filesystem::file_time_type stamp;
        std::filesystem::file_time_type cudaStamp;  // NVIDIA's engines have a folder of their own
        Pack pack;
    };
    std::mutex m_packLock;
    std::array<PackSeen, 8> m_packs{};  // standard then precise, each with every audio::SingEngine
};

SharedSingHost& SharedSing();

}  // namespace ampify::win
