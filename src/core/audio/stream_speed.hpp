#pragma once

// Apple's stereo stream at another speed. Apple's player takes a speed for its clock but sends its sound at the normal
// speed whatever it is told (measured 15/12/2026). The audio hooks therefore ask it
// for more or fewer frames than Windows has room for (InputFor), and this class turns what it wrote into what Windows
// takes (OutputFor, Render): the pitch kept (Signalsmith Stretch) or following the speed, as a record played faster.
// Portable: the hooks (src/win/audio/audio_hooks.cpp) drive it, the tests feed it synthetic buffers.
//
// Threads: made and Prepare'd where allocating is fine (not on the audio thread); the rest on the stream's audio
// thread, one at a time.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace ampify::automix {
class TempoStretch;
}

namespace ampify::audio {

class StreamSpeed {
public:
    // Stereo at `sampleRate`, with room for `capacityFrames` frames of Apple's at once.
    StreamSpeed(int sampleRate, uint32_t capacityFrames);
    ~StreamSpeed();
    StreamSpeed(const StreamSpeed&) = delete;
    StreamSpeed& operator=(const StreamSpeed&) = delete;

    int SampleRate() const { return m_rate; }
    uint32_t Capacity() const { return m_capacity; }

    // The frames Apple's player is to write so that, played at `speed`, they fill `space` frames of Windows' buffer;
    // at most `most` (the buffer Apple knows of).
    static uint32_t InputFor(uint32_t space, double speed, uint32_t most);

    // The same, fewer while what this holds of the song drains (Straighten).
    uint32_t InputNow(uint32_t space, double speed, uint32_t most) const;

    // Where Apple's player writes its frames: Capacity() frames of interleaved stereo.
    float* Staging() { return m_staging.data(); }

    // The frames Windows gets for `inFrames` of Apple's at `speed`, at most `space`. The fraction left is carried to
    // the next block, so that the count over time is the speed's.
    uint32_t OutputFor(uint32_t inFrames, double speed, uint32_t space);

    // Plays `inFrames` of Staging() into `out` (`outFrames` of interleaved stereo): the pitch kept, or following the
    // speed (`pitchFollows`). A change of way starts the other one afresh.
    void Render(uint32_t inFrames, float* out, uint32_t outFrames, bool pitchFollows);

    // For a song back at the normal speed, its pitch kept all along: out of the stretcher for good, nothing skipped nor
    // said twice. The sound crosses to Apple's own frames, as far behind as the stretcher is; then what is held of them
    // drains, Apple's player asked for half the frames, until each goes out as it comes (Straight).
    void Straighten();
    bool Straight() const { return m_leaving && m_held == 0 && m_crossed >= m_crossing; }

    // Seconds of the song this holds at `speed`: written by Apple's player, not yet given to Windows.
    double Held(double speed) const;

    // A new stream (a song, a seek): nothing of the old one is played.
    void Reset();

private:
    void Resample(uint32_t inFrames, float* out, uint32_t outFrames);
    void Keep(uint32_t inFrames);
    void RenderHeld(uint32_t inFrames, float* out, uint32_t outFrames);
    bool Draining() const { return m_leaving && m_crossed >= m_crossing; }

    int m_rate;
    uint32_t m_capacity;
    std::vector<float> m_staging;
    std::vector<float> m_joined;  // the resampler's view: its 3 last frames, then the block
    std::unique_ptr<automix::TempoStretch> m_stretch;
    double m_carry = 0;  // output frames owed, less than one
    bool m_lastFollowed = false;

    std::vector<float> m_past;  // Apple's last frames, a ring, for Straighten
    uint64_t m_kept = 0;        // frames put there since the stream started
    size_t m_held = 0;          // of them, those not yet played, once leaving
    bool m_leaving = false;
    uint32_t m_crossing;        // frames the crossing takes, and how far it is
    uint32_t m_crossed = 0;
};

// One StreamSpeed per sample rate and buffer size, made when a stream first needs it and kept for good: the audio thread
// of a stream on its way out may still be in it. One caller at a time.
class StreamSpeeds {
public:
    StreamSpeed* For(int sampleRate, uint32_t bufferFrames);

private:
    std::vector<std::unique_ptr<StreamSpeed>> m_made;
};

}  // namespace ampify::audio
