#pragma once

// Ampify.audio's steps on the rendered samples: the equalizer (after the gain, before the soft knee), the live
// loudness and the analysis frames. The Windows hooks (src/win/audio/audio_hooks.cpp) call it; it has no Windows code,
// so the tests drive it with synthetic buffers.
//
// It works on Ampify's own hooks, the stereo IAudioRenderClient stream and the Dolby Atmos spatial objects, and
// never on Apple's audio tap, which Apple skips for Atmos. The samples stay in the
// buffers Apple Music already hands to Windows: nothing is copied out but small frames of numbers.
//
// Threads: the stream methods run on the stream's audio thread, the object methods on the spatial audio thread.
// The two paths share nothing but the engine, which is thread-safe.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "audio_engine.hpp"
#include "equalizer.hpp"
#include "live_loudness.hpp"
#include "object_pass.hpp"
#include "sample_stage.hpp"

namespace ampify::audio {

// The equalizer of one path: one EqProcessor per stream or per spatial object, over the engine's settings, at most
// `maxProcessors` of them. Inactive (the samples untouched) while the settings are flat and every processor has rung
// out, those of the streams that ended aside.
class EqStage : public SampleStage {
public:
    EqStage(const EqSettings& settings, size_t maxProcessors);

    void SetSampleRate(double sampleRate) { m_rate = sampleRate; }

    bool Active() override;
    void Run(const void* key, float* interleaved, size_t frames, int channels) override;

    size_t Processors() const { return m_streams.size(); }

private:
    struct Stream {
        std::unique_ptr<EqProcessor> processor;
        std::uint64_t ranAt = 0;  // m_ran at its last block
    };

    bool Ended(const Stream& stream) const;

    const EqSettings& m_settings;
    size_t m_max;
    double m_rate = kStartSampleRate;
    bool m_running = false;
    std::uint64_t m_ran = 0;  // frames filtered so far, all streams together
    std::unordered_map<const void*, Stream> m_streams;
};

class SamplePath {
public:
    explicit SamplePath(AudioEngine& engine);

    // ---- Stereo stream (IAudioRenderClient, after the player volume) ----

    // Before the gain: the live loudness, divided by the player volume.
    void BeforeStream(const float* samples, size_t frames, int channels, int sampleRate, float playerVolume);
    // The equalizer stage for ApplyCurve, at the stream's rate.
    SampleStage* StreamStage(int sampleRate);
    // The same equalizer for a second stereo stream that plays at the same time, on a thread of its own (AutoMix).
    SampleStage* SecondStreamStage(int sampleRate);
    // After the gain, the equalizer and the knee: the analysis sees what is heard, slider at full.
    void AfterStream(const float* samples, size_t frames, int channels, int sampleRate, float playerVolume);

    // ---- Dolby Atmos spatial objects (before the slider volume) ----

    // The equalizer stage for ObjectPass::Process, at the objects' rate.
    SampleStage* ObjectStage(int sampleRate);
    // After ObjectPass::Process: the live loudness from the pass's power (before the gain), and the analysis of the
    // objects summed to mono (after the gain and the equalizer).
    void AfterObjects(std::span<const ObjectBuffer> objects, size_t frames, int sampleRate, const PassLevels& levels);

private:
    AudioEngine& m_engine;
    EqStage m_streamEq;
    EqStage m_secondEq;
    EqStage m_objectEq;
    LiveLoudness m_streamLoudness;
    LiveLoudness m_objectLoudness;
    std::vector<float> m_mix;  // objects summed, spatial thread only
};

}  // namespace ampify::audio
