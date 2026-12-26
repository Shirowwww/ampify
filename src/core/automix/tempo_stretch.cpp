#include "tempo_stretch.hpp"

#include "signalsmith-stretch.h"

namespace ampify::automix {

namespace {

// Interleaved sound seen as buffer[channel][index], which is all the stretcher asks of a buffer.
template <typename Sample>
struct Interleaved {
    Sample* samples;
    int channels;
    struct Channel {
        Sample* samples;
        int channel;
        int channels;
        Sample& operator[](int index) const { return samples[index * channels + channel]; }
    };
    Channel operator[](int channel) const { return {samples, channel, channels}; }
};

}  // namespace

struct TempoStretch::Engine {
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    int channels = 2;
};

TempoStretch::TempoStretch(int sampleRate, int channels) : m_engine(std::make_unique<Engine>()) {
    m_engine->channels = channels;
    // The work is spread over the calls (one more interval of latency): no spike on the audio thread.
    m_engine->stretch.presetDefault(channels, static_cast<float>(sampleRate), true);
}

TempoStretch::~TempoStretch() = default;

int TempoStretch::InputLatency() const { return m_engine->stretch.inputLatency(); }

int TempoStretch::OutputLatency() const { return m_engine->stretch.outputLatency(); }

int TempoStretch::Latency() const { return InputLatency() + OutputLatency(); }

void TempoStretch::Reset() { m_engine->stretch.reset(); }

void TempoStretch::Process(const float* in, size_t inFrames, float* out, size_t outFrames) {
    const int channels = m_engine->channels;
    m_engine->stretch.process(Interleaved<const float>{in, channels}, static_cast<int>(inFrames),
                              Interleaved<float>{out, channels}, static_cast<int>(outFrames));
}

}  // namespace ampify::automix
