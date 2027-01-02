#include "audio_share.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>

namespace ampify::audio {

namespace {

constexpr int64_t kWantedForMs = 2000;
constexpr int64_t kFrameFreshMs = 300;
constexpr int kReadAttempts = 8;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Odd whatever it was: an engine killed in the middle of a write left it odd, and one more would then say "written"
// during each write of the next engine and "being written" between them.
void BeginWrite(SharedAudio& block) {
    block.sequence.store((block.sequence.load(std::memory_order_relaxed) + 1) | 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
}

void EndWrite(SharedAudio& block) {
    std::atomic_thread_fence(std::memory_order_release);
    block.sequence.fetch_add(1, std::memory_order_relaxed);
}

constexpr double kMilli = 1000.0;
constexpr uint32_t kMilliMax = 1000;
constexpr uint32_t kMaxDelayMs = 60 * 1000;

uint32_t ToMilli(double unit) {
    if (!(unit > 0)) return 0;  // also NaN
    return static_cast<uint32_t>(std::lround(std::min(unit, 1.0) * kMilli));
}

double FromMilli(uint32_t milli) { return std::min(milli, kMilliMax) / kMilli; }

constexpr uint64_t kBitsRoom = 256;  // SharedAudio::songBits
constexpr int kMaxBits = 64;

// A song's catalog id as a number, 0 when it is none or leaves no room for the bits.
uint64_t CatalogNumber(std::string_view catalogId) {
    uint64_t number = 0;
    const char* end = catalogId.data() + catalogId.size();
    const auto [stop, error] = std::from_chars(catalogId.data(), end, number);
    return error == std::errc() && stop == end && number < (uint64_t{1} << 56) ? number : 0;
}

// What was stored, or the first value (the "nothing" one) when the number is not one of the enum's.
template <typename Enum>
Enum Checked(uint32_t raw, Enum last) {
    return raw <= static_cast<uint32_t>(last) ? static_cast<Enum>(raw) : static_cast<Enum>(0);
}

}  // namespace

bool ClaimShared(SharedAudio& block) {
    uint32_t unused = 0;
    if (block.magic.compare_exchange_strong(unused, SharedAudio::kMagic)) {
        block.volume = kNaN;
        block.momentary = kNaN;
        block.shortTerm = kNaN;
        block.singRequestMusicMilli.store(1000, std::memory_order_relaxed);  // no request yet: all of the music
        block.layout.store(SharedAudio::kLayout, std::memory_order_release);
        return true;
    }
    // Claimed by the other process: its layout may land a moment after its magic, and every read checks both.
    return unused == SharedAudio::kMagic;
}

bool SharedUsable(const SharedAudio& block) {
    return block.magic.load(std::memory_order_acquire) == SharedAudio::kMagic &&
           block.layout.load(std::memory_order_acquire) == SharedAudio::kLayout;
}

void WriteSharedFrame(SharedAudio& block, const AnalysisFrame& frame, const TempoEstimate& tempo,
                      const std::vector<double>& bandFrequencies, int64_t nowMs) {
    BeginWrite(block);
    block.bandCount = static_cast<uint32_t>(std::min(frame.bandsDb.size(), SharedAudio::kMaxBands));
    std::copy_n(frame.bandsDb.begin(), block.bandCount, block.bandsDb);
    for (uint32_t i = 0; i < block.bandCount; i++) {
        block.bandHz[i] = i < bandFrequencies.size() ? static_cast<float>(bandFrequencies[i]) : 0.0f;
    }
    block.rms = frame.rms;
    block.peak = frame.peak;
    block.bpm = tempo.bpm;
    block.confidence = tempo.confidence;
    block.frames++;
    block.frameAtMs = nowMs;
    EndWrite(block);
}

void WriteSharedStatus(SharedAudio& block, std::optional<double> volume, const LoudnessReading& loudness, int64_t nowMs) {
    BeginWrite(block);
    block.volume = volume.value_or(kNaN);
    block.momentary = loudness.momentary.value_or(kNaN);
    block.shortTerm = loudness.shortTerm.value_or(kNaN);
    block.statusAtMs = nowMs;
    EndWrite(block);
}

void WriteSharedBeat(SharedAudio& block, float force, int64_t atMs) {
    if (!SharedUsable(block)) return;
    block.beatForceMilli.store(ToMilli(force), std::memory_order_relaxed);
    block.beatAtMs.store(atMs, std::memory_order_relaxed);
    block.beatCount.fetch_add(1, std::memory_order_release);
}

BeatHit ReadSharedBeat(const SharedAudio& block) {
    BeatHit hit;
    if (!SharedUsable(block)) return hit;
    hit.count = block.beatCount.load(std::memory_order_acquire);
    hit.force = static_cast<float>(FromMilli(block.beatForceMilli.load(std::memory_order_relaxed)));
    hit.atMs = block.beatAtMs.load(std::memory_order_relaxed);
    return hit;
}

void WriteSongBits(SharedAudio& block, std::string_view catalogId, int bits) {
    if (!SharedUsable(block)) return;
    const uint64_t id = bits > 0 && bits <= kMaxBits ? CatalogNumber(catalogId) : 0;
    block.songBits.store(id ? id * kBitsRoom + static_cast<uint64_t>(bits) : 0, std::memory_order_relaxed);
}

int ReadSongBits(const SharedAudio& block, std::string_view catalogId) {
    const uint64_t id = CatalogNumber(catalogId);
    if (id == 0 || !SharedUsable(block)) return 0;
    const uint64_t song = block.songBits.load(std::memory_order_relaxed);
    return song / kBitsRoom == id ? static_cast<int>(song % kBitsRoom) : 0;
}

bool SharedWanted(const SharedAudio& block, int64_t nowMs) {
    return block.wantedUntilMs.load(std::memory_order_relaxed) > nowMs;
}

bool SamplesWanted(const SharedAudio& block, int64_t nowMs) {
    // Sing works on the samples: asking for it puts the hooks in like any other listener.
    SingRequest sing;
    const bool singing = ReadSingRequest(block, sing) && sing.mode != SingMode::Off;
    // So is a speed: the interface asks for it once, maybe seconds before the engine has started.
    const uint32_t rate = block.rateRequestMilli.load(std::memory_order_relaxed);
    const bool speed = rate != 0 && rate != 1000;
    return singing || speed || SharedWanted(block, nowMs);
}

bool SoundWanted(const SharedAudio& block, int64_t nowMs) {
    return SamplesWanted(block, nowMs) || block.soundWantedUntilMs.load(std::memory_order_relaxed) > nowMs;
}

void DemandShared(SharedAudio& block, int64_t nowMs) {
    block.wantedUntilMs.store(nowMs + kWantedForMs, std::memory_order_relaxed);
}

void DemandSound(SharedAudio& block, int64_t nowMs) {
    block.soundWantedUntilMs.store(nowMs + kWantedForMs, std::memory_order_relaxed);
}

bool WriteSingRequest(SharedAudio& block, SingMode mode, double voice, SingModel model, double music,
                      SingEngine engine) {
    if (!SharedUsable(block)) return false;
    block.singRequestMode.store(static_cast<uint32_t>(mode), std::memory_order_relaxed);
    block.singRequestVoiceMilli.store(ToMilli(voice), std::memory_order_relaxed);
    block.singRequestMusicMilli.store(ToMilli(music), std::memory_order_relaxed);
    block.singRequestModel.store(static_cast<uint32_t>(model), std::memory_order_relaxed);
    block.singRequestEngine.store(static_cast<uint32_t>(engine), std::memory_order_relaxed);
    block.singRequestSequence.fetch_add(1, std::memory_order_release);
    return true;
}

bool ReadSingRequest(const SharedAudio& block, SingRequest& out) {
    if (!SharedUsable(block)) return false;
    out.sequence = block.singRequestSequence.load(std::memory_order_acquire);
    out.mode = Checked(block.singRequestMode.load(std::memory_order_relaxed), SingMode::Studio);
    out.voice = FromMilli(block.singRequestVoiceMilli.load(std::memory_order_relaxed));
    out.music = FromMilli(block.singRequestMusicMilli.load(std::memory_order_relaxed));
    out.model = Checked(block.singRequestModel.load(std::memory_order_relaxed), SingModel::Precise);
    out.engine = Checked(block.singRequestEngine.load(std::memory_order_relaxed), SingEngine::TensorRt);
    return true;
}

bool WriteSingStatus(SharedAudio& block, const SingStatus& status) {
    if (!SharedUsable(block)) return false;
    double delay = std::isfinite(status.delaySeconds) ? std::max(status.delaySeconds, 0.0) : 0.0;
    block.singMode.store(static_cast<uint32_t>(status.mode), std::memory_order_relaxed);
    block.singPhase.store(static_cast<uint32_t>(status.phase), std::memory_order_relaxed);
    block.singProgressMilli.store(ToMilli(status.progress), std::memory_order_relaxed);
    block.singDelayMs.store(static_cast<uint32_t>(std::min(delay * kMilli, static_cast<double>(kMaxDelayMs))),
                            std::memory_order_relaxed);
    block.singStudio.store(static_cast<uint32_t>(status.studio), std::memory_order_relaxed);
    block.singEngine.store(static_cast<uint32_t>(status.engine), std::memory_order_relaxed);
    const double micros = std::isfinite(status.windowMs) ? std::clamp(status.windowMs * kMilli, 0.0, 1e9) : 0.0;
    block.singWindowMicros.store(static_cast<uint32_t>(std::lround(micros)), std::memory_order_relaxed);
    block.singEngineNote.store(static_cast<uint32_t>(status.engineNote), std::memory_order_relaxed);
    block.singReason.store(static_cast<uint32_t>(status.reason), std::memory_order_release);
    return true;
}

bool ReadSingStatus(const SharedAudio& block, SingStatus& out) {
    if (!SharedUsable(block)) return false;
    std::atomic_thread_fence(std::memory_order_acquire);
    out.mode = Checked(block.singMode.load(std::memory_order_relaxed), SingMode::Studio);
    out.phase = Checked(block.singPhase.load(std::memory_order_relaxed), SingPhase::Failed);
    out.progress = FromMilli(block.singProgressMilli.load(std::memory_order_relaxed));
    out.delaySeconds = block.singDelayMs.load(std::memory_order_relaxed) / kMilli;
    out.studio = Checked(block.singStudio.load(std::memory_order_relaxed), SingStudio::No);
    out.reason = Checked(block.singReason.load(std::memory_order_relaxed), SingReason::SampleRate);
    out.engine = Checked(block.singEngine.load(std::memory_order_relaxed), SingEngine::TensorRt);
    out.windowMs = block.singWindowMicros.load(std::memory_order_relaxed) / kMilli;
    out.engineNote = Checked(block.singEngineNote.load(std::memory_order_relaxed), SingEngineNote::LoadFailed);
    return true;
}

bool ReadShared(const SharedAudio& block, int64_t nowMs, SharedAudioReading& out) {
    if (!SharedUsable(block)) return false;
    for (int attempt = 0; attempt < kReadAttempts; attempt++) {
        uint32_t before = block.sequence.load(std::memory_order_acquire);
        if (before % 2 != 0) continue;
        SharedAudio copy{};
        uint32_t bands = std::min<uint32_t>(block.bandCount, SharedAudio::kMaxBands);
        std::copy_n(block.bandsDb, bands, copy.bandsDb);
        std::copy_n(block.bandHz, bands, copy.bandHz);
        copy.rms = block.rms;
        copy.peak = block.peak;
        copy.bpm = block.bpm;
        copy.confidence = block.confidence;
        copy.volume = block.volume;
        copy.momentary = block.momentary;
        copy.shortTerm = block.shortTerm;
        copy.frames = block.frames;
        copy.frameAtMs = block.frameAtMs;
        copy.statusAtMs = block.statusAtMs;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (block.sequence.load(std::memory_order_relaxed) != before) continue;

        out = SharedAudioReading{};
        out.frames = copy.frames;
        if (copy.frames > 0) out.bandFrequencies.assign(copy.bandHz, copy.bandHz + bands);
        if (copy.frames > 0 && nowMs - copy.frameAtMs <= kFrameFreshMs) {
            AnalysisFrame frame;
            frame.bandsDb.assign(copy.bandsDb, copy.bandsDb + bands);
            frame.rms = copy.rms;
            frame.peak = copy.peak;
            out.frame = std::move(frame);
            out.tempo = {copy.bpm, copy.confidence};
        }
        out.volume = KnownValue(copy.volume);
        if (copy.statusAtMs > 0 && nowMs - copy.statusAtMs <= kLoudnessFreshMs) {
            out.loudness = {KnownValue(copy.momentary), KnownValue(copy.shortTerm)};
        }
        return true;
    }
    return false;
}

}  // namespace ampify::audio
