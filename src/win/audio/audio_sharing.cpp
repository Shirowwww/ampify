#include "audio_sharing.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include "../../core/extensions/gain_board.hpp"
#include "../../core/kit/sing_pack.hpp"
#include "nvidia_card.hpp"
#include "../system/win_common.hpp"
#include "audio_hooks.hpp"
#include "output_stereo.hpp"

namespace ampify::win {

namespace {

// Named after the layout, so builds of two layouts never map the same block.
std::wstring MappingName() { return L"Local\\Ampify.Audio." + std::to_wstring(audio::SharedAudio::kLayout); }
constexpr const char* kShareUser = "ampify:interface";  // the engine's analysis user for the interface process
constexpr auto kStatusEvery = std::chrono::milliseconds(100);
constexpr auto kPollEvery = std::chrono::milliseconds(50);

constexpr int64_t kStartAgainMs = 5000;  // after a start that failed: no output to play on yet

// What this process's own elements ask of the samples (MIDI, the remote control and engine scripts).
bool EngineUsesSound(audio::AudioEngine& engine) {
    return engine.AnalysisWanted() || !engine.Eq().IsFlat() || ElementGains().Linear() != 1.0f;
}

// The block's sequence allows one writer: the status loop and the frame delivery take turns.
std::mutex g_writeLock;

}  // namespace

audio::SharedAudio* SharedAudioBlock() {
    static audio::SharedAudio* block = [] () -> audio::SharedAudio* {
        // Never unmapped: the other process and this one's threads may use it until the process exits.
        HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                            static_cast<DWORD>(sizeof(audio::SharedAudio)), MappingName().c_str());
        if (!mapping) return nullptr;
        void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(audio::SharedAudio));
        if (!view) {
            CloseHandle(mapping);
            return nullptr;
        }
        auto* shared = static_cast<audio::SharedAudio*>(view);  // a new mapping is all zero, as ClaimShared expects
        if (!audio::ClaimShared(*shared)) return nullptr;
        return shared;
    }();
    return block;
}

int64_t SharedAudioNowMs() { return static_cast<int64_t>(GetTickCount64()); }

double SharedPlaybackRate() {
    audio::SharedAudio* block = SharedAudioBlock();
    const uint32_t milli = block ? block->rateMilli.load() : 0;
    return milli ? milli / 1000.0 : 1.0;
}

bool SharedPitchFollowsRate() {
    audio::SharedAudio* block = SharedAudioBlock();
    return block && block->pitchMode.load() == audio::SharedAudio::kPitchFollows;
}

int SharedSongBits(const std::string& catalogId) {
    audio::SharedAudio* block = SharedAudioBlock();
    return block ? audio::ReadSongBits(*block, catalogId) : 0;
}

void StartAudioSharing(audio::AudioEngine& engine, Journal& journal, std::function<bool()> startSound) {
    audio::SharedAudio* block = SharedAudioBlock();
    if (!block) {
        journal.Write("Audio sharing: Windows refused the shared memory, the interface will not see the sound");
        return;
    }
    std::thread([&engine, &journal, block, startSound = std::move(startSound)] {
        bool subscribed = false;
        auto soundStarted = std::make_shared<std::atomic<bool>>(false);  // or starting
        int64_t startAgainAt = 0;
        // The block outlives this process: what an earlier one applied is not applied in this one.
        block->rateMilli.store(0);
        block->pitchMode.store(0);
        block->songBits.store(0);
        while (true) {
            int64_t now = SharedAudioNowMs();
            const bool stereoOutput = audio_hooks::FollowOutput();  // Apple's player is only known through the hooks
            if (audio::SharedUsable(*block)) {
                {
                    std::lock_guard<std::mutex> writing(g_writeLock);
                    audio::WriteSharedStatus(*block, engine.PlayerVolume(), engine.Loudness(), now);
                }
                bool wanted = audio::SharedWanted(*block, now);
                if (startSound && !*soundStarted && now >= startAgainAt &&
                    (audio::SoundWanted(*block, now) || EngineUsesSound(engine) || stereoOutput ||
                     audio_hooks::WaitingToStart())) {
                    *soundStarted = true;
                    startAgainAt = now + kStartAgainMs;
                    std::thread([startSound, soundStarted] {  // may wait for Apple's audio modules: not on this loop
                        if (!startSound()) *soundStarted = false;
                    }).detach();
                }
                if (wanted && !subscribed) {
                    engine.OnBassHit([block](float force, double afterSeconds) {
                        audio::WriteSharedBeat(*block, force,
                                               SharedAudioNowMs() + static_cast<int64_t>(afterSeconds * 1000));
                    });
                    engine.StartDeliveryThread();
                    engine.SubscribeFrames(kShareUser, [&engine, block](const audio::AnalysisFrame& frame) {
                        AudioAnalysisResult analysis = engine.Analyze(kShareUser);
                        std::lock_guard<std::mutex> writing(g_writeLock);
                        audio::WriteSharedFrame(*block, frame, analysis.tempo, analysis.bandFrequencies,
                                                SharedAudioNowMs());
                    });
                    journal.Write("Audio sharing: the interface asks for the analysis");
                } else if (!wanted && subscribed) {
                    engine.Release(kShareUser);
                }
                subscribed = wanted;
                // Whether the pitch follows the speed, then the speed, as the interface asked once the hooks are in
                // place, so the speed starts in the pitch's way.
                const uint32_t pitch = block->pitchRequest.load();
                if (pitch != 0 && pitch != block->pitchMode.load()) {
                    audio_hooks::SetPitchFollowsRate(pitch == audio::SharedAudio::kPitchFollows);
                    block->pitchMode.store(pitch);
                    journal.Write(pitch == audio::SharedAudio::kPitchFollows ? "Player: the pitch follows the speed"
                                                                              : "Player: the pitch stays at any speed");
                }
                uint32_t rate = block->rateRequestMilli.load();
                // Without the hooks only Apple's clock would take the speed, not the sound.
                if (rate != 0 && rate != block->rateMilli.load() && audio_hooks::Placed() &&
                    audio_hooks::SetPlaybackRate(rate / 1000.0)) {
                    block->rateMilli.store(rate);
                    journal.Write("Player: speed " + std::to_string(rate / 1000.0).substr(0, 4));
                }
                audio_hooks::KeepClockMoving();
                audio_hooks::ShareSongBits(*block);
                if (audio::SamplesWanted(*block, now) || EngineUsesSound(engine)) audio_hooks::FollowSongUnderWay();
            }
            std::this_thread::sleep_for(kStatusEvery);
        }
    }).detach();
}

void SharedAudioHost::SubscribeFrames(const std::string& elementId, FrameSink sink) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_sinks[elementId] = std::move(sink);
    if (m_polling) return;
    m_polling = true;
    std::thread([this] { Poll(); }).detach();
}

void SharedAudioHost::Poll() {
    while (true) {
        std::this_thread::sleep_for(kPollEvery);
        std::lock_guard<std::mutex> guard(m_lock);  // held while the sinks run: Release waits for a delivery
        if (m_sinks.empty()) {
            m_polling = false;
            return;
        }
        audio::SharedAudio* block = SharedAudioBlock();
        if (!block) continue;
        int64_t now = SharedAudioNowMs();
        audio::DemandShared(*block, now);
        audio::SharedAudioReading reading;
        if (!audio::ReadShared(*block, now, reading) || !reading.frame || reading.frames == m_delivered) continue;
        m_delivered = reading.frames;
        for (auto& [id, sink] : m_sinks) {
            if (sink) sink(*reading.frame);
        }
    }
}

AudioAnalysisResult SharedAudioHost::Analyze(const std::string&) {
    AudioAnalysisResult result;
    // Until the engine wrote a frame: the layout the analysis starts with, as the engine answers before any audio.
    static const auto* starting = new std::vector<double>(audio::AudioAnalyzer().BandCentres());  // read until exit
    result.bandFrequencies = *starting;
    audio::SharedAudio* block = SharedAudioBlock();
    if (!block) return result;
    int64_t now = SharedAudioNowMs();
    audio::DemandShared(*block, now);  // the first call starts the analysis, as in the engine
    audio::SharedAudioReading reading;
    if (!audio::ReadShared(*block, now, reading)) return result;
    result.tempo = reading.tempo;
    result.loudness = reading.loudness;
    result.frame = reading.frame;
    if (!reading.bandFrequencies.empty()) result.bandFrequencies = std::move(reading.bandFrequencies);
    return result;
}

LoudnessReading SharedAudioHost::Loudness() {
    audio::SharedAudio* block = SharedAudioBlock();
    audio::SharedAudioReading reading;
    if (!block || !audio::ReadShared(*block, SharedAudioNowMs(), reading)) return {};
    return reading.loudness;
}

std::optional<double> SharedAudioHost::PlayerVolume() {
    audio::SharedAudio* block = SharedAudioBlock();
    if (!block) return std::nullopt;
    int64_t now = SharedAudioNowMs();
    audio::DemandSound(*block, now);  // Apple's volume is only seen through the sample hooks, which this starts
    audio::SharedAudioReading reading;
    if (!audio::ReadShared(*block, now, reading)) return std::nullopt;
    return reading.volume;
}

void SharedAudioHost::Release(const std::string& elementId) {
    std::lock_guard<std::mutex> guard(m_lock);
    m_sinks.erase(elementId);
}

SharedAudioHost& InterfaceAudio() {
    static SharedAudioHost* host = new SharedAudioHost();  // leaked on purpose: see the header
    return *host;
}

bool SharedSingHost::Set(audio::SingMode mode, double voice, audio::SingModel model, double music,
                         audio::SingEngine engine) {
    audio::SharedAudio* block = SharedAudioBlock();
    return block && audio::WriteSingRequest(*block, mode, voice, model, music, engine);
}

std::optional<audio::SingRequest> SharedSingHost::Request() {
    audio::SharedAudio* block = SharedAudioBlock();
    audio::SingRequest request;
    if (!block || !audio::ReadSingRequest(*block, request)) return std::nullopt;
    return request;
}

std::optional<audio::SingStatus> SharedSingHost::Status() {
    audio::SharedAudio* block = SharedAudioBlock();
    audio::SingStatus status;
    if (!block || !audio::ReadSingStatus(*block, status)) return std::nullopt;
    return status;
}

// The interface reads the state four times a second, and opening the pack's files every two seconds was half of what
// the extensions cost during playback (profile of 05/12/2026). The folders' write times, read every two seconds at most,
// change when a download adds, replaces or removes a file; their files are looked at again then, or once a minute. An
// engine asked by name adds its download, on an NVIDIA card only (elsewhere DirectML runs and nothing is fetched).
std::optional<SingHost::Pack> SharedSingHost::PackFor(audio::SingModel model, audio::SingEngine engine) {
    constexpr auto kStampAgain = std::chrono::seconds(2);
    constexpr auto kLookAgain = std::chrono::minutes(1);
    constexpr size_t kEngines = 4;
    const sing_pack::Model& files = model == audio::SingModel::Precise ? sing_pack::kPrecise : sing_pack::kStandard;
    const size_t index = (model == audio::SingModel::Precise ? kEngines : 0) + static_cast<size_t>(engine) % kEngines;
    std::lock_guard lock(m_packLock);
    const auto now = std::chrono::steady_clock::now();
    PackSeen& seen = m_packs[index];
    const bool never = seen.lookedAt == std::chrono::steady_clock::time_point{};
    if (!never && now - seen.stampedAt < kStampAgain) return seen.pack;
    const std::filesystem::path folder = KitDirectory() / L"sing";
    const std::filesystem::path cuda = folder / std::string(sing_pack::kCudaFolder);
    std::error_code error;
    const std::filesystem::file_time_type stamp = std::filesystem::last_write_time(folder, error);
    const std::filesystem::file_time_type cudaStamp = std::filesystem::last_write_time(cuda, error);
    seen.stampedAt = now;
    const bool same = stamp == seen.stamp && cudaStamp == seen.cudaStamp;
    if (!never && same && now - seen.lookedAt < kLookAgain) return seen.pack;
    const sing_pack::Look look = sing_pack::LookAt(folder, files);
    const bool nvidia = HasNvidiaCard();
    const bool named = nvidia && (engine == audio::SingEngine::Cuda || engine == audio::SingEngine::TensorRt);
    const std::uint64_t engineSize = named ? sing_pack::EngineDownloadSize(cuda, engine == audio::SingEngine::TensorRt)
                                           : 0;
    seen.pack = {look.ready && engineSize == 0, look.downloadSize + engineSize, nvidia};
    seen.stamp = stamp;
    seen.cudaStamp = cudaStamp;
    seen.lookedAt = now;
    return seen.pack;
}

SharedSingHost& SharedSing() {
    static SharedSingHost* host = new SharedSingHost();  // leaked on purpose, like InterfaceAudio
    return *host;
}

}  // namespace ampify::win
