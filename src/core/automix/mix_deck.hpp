#pragma once

// AutoMix's deck: carries the end of the current song (A) while Apple's player moves on to the next one (B).
//
// Apple's player makes a new output stream for each song, so no sound of A can ride its stream past the switch. A
// second player plays A again, a few seconds ahead, into a stream of its own, and that stream is the deck's: what
// the second player writes there waits here, and what leaves in its place is the deck's copy of A, late by exactly
// what it takes to be Apple's own A to the sample (Align). The deck's copy then replaces Apple's in a crossfade of
// two identical sounds, Apple's player is free to move on to B, and the deck owns both songs apart: a volume, a low
// shelf and a filter for each, A's speed (TempoStretch), which the seconds of lead pay for, an echo of A and a loop
// of A that it keeps once the second player has given it.
//
// Two streams are in step when Windows takes the same frames from both at the same time. It takes them in whole
// periods, from every stream at once, so how far apart two streams are is a whole number of periods, known exactly
// from what each stream had waiting when it was written (Block).
//
// Three threads: the one that runs the mix (Open, Close, Align, SetStretch, SetGains, Time) and the audio threads of
// the two streams (ProcessMain, ProcessTail). Pure C++.

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "mix_plan.hpp"
#include "remix_fx.hpp"
#include "remix_plan.hpp"
#include "reverb.hpp"

namespace ampify::automix {

class TempoStretch;

// 0..1 each. `main` is Apple's stream as it comes, `tail` the deck's copy of A; the lows are what is left of each
// one's bass. The filters are how far each is filtered, 0 not at all: Apple's stream through a low-pass (B comes in
// muffled), the deck's copy through a high-pass (A leaves thin). The echo takes the deck's A before its volume
// (`echoSend`), so that it rings on once A is gone, and is heard at `echoReturn`. `mainThin` and `tailMuffle` are the
// crossover (GainKey's bThin and aMuffle): Apple's stream through a steep high-pass, the deck's copy through a steep
// low-pass.
struct DeckGains {
    double main = 1;
    double tail = 0;
    double mainLow = 1;
    double tailLow = 1;
    double mainFilter = 0;
    double tailFilter = 0;
    double echoSend = 0;
    double echoReturn = 0;
    double mainThin = 0;
    double tailMuffle = 0;
    // 1: B (Apple's stream) in the stabs SetGate gave, A dipping under each; 0: neither.
    double gate = 0;
    // How much of the deck's A, filtered, goes into its reverb (SetReverb), heard with A at A's volume.
    double reverbSend = 0;
    // The plan's curves (Curves): a low-pass and a high-pass on each, in hertz; 0: none.
    double mainLowPass = 0;
    double mainHighPass = 0;
    double tailLowPass = 0;
    double tailHighPass = 0;
};

struct DeckStep {
    double lead = 0;   // seconds the second player runs ahead of what the deck plays
    double match = 0;  // how alike the two copies are where they were compared, 1 for the same sound
    double scale = 1;  // the second player's samples times this are Apple's
};

// One block of a stream, as its player hands it to Windows.
struct DeckBlock {
    // Names the stream, never 0: a player makes a new one for each song and at each seek. Not its address, which
    // Windows hands out again to the next stream.
    std::uint64_t stream = 0;
    size_t queued = 0;             // frames written before this block that Windows had not taken yet
    double now = 0;                // a steady clock, seconds
    // How many frames of nothing it starts with, where it cannot be told from its samples: played at another speed,
    // a song comes out later than it went in (StreamSpeed). -1: its samples tell.
    std::int64_t empty = -1;
};

class MixDeck {
public:
    MixDeck();
    ~MixDeck();

    // ---- the mix's thread

    // Starts listening to both streams, at Apple's stream's rate, keeping `holdSeconds` of the second player's sound.
    // `channels` interleaved in each block: 2 for stereo streams, one per object for Dolby Atmos (kMaxChannels at most).
    void Open(int sampleRate, double holdSeconds, int channels = 2);
    static constexpr int kMaxChannels = 64;
    void Close();  // both streams pass untouched again

    // Finds Apple's last quarter of a second in the second player's sound, around `leadHint` seconds behind its
    // newest sample, and plays from there on, in step with Apple's stream. `aTime` is A's time now, `volume` the
    // user's volume now. Empty when the sound is too quiet to recognise, is not found, or the streams are too new
    // to tell how far apart they are. A lead that cannot be played (not ahead, or further than what is kept) is
    // returned and nothing more. While the deck's copy is heard, nothing moves.
    std::optional<DeckStep> Align(double leadHint, double aTime, double volume);

    // A's speed moves from 1 at `from` (A's time) to `rate` at `first`, evenly in the listener's time, then stays.
    void SetStretch(double from, double first, double rate);
    // A's speed moves from 1 at `from` to `rate` at `to`, evenly in its own time (MixPlan::glideTo), then stays.
    void SetGlide(double from, double to, double rate);
    // Seconds of B by which it must start ahead of its place to be heard there, its stream played from `speed` on by
    // a stretch like A's. 0 without one.
    double NextLead(double speed) const;
    // A falls `seconds` further behind (goes that far on, when negative) over the next second, at the same pitch:
    // Apple's player started B that much later than made up for, which shows only once B plays. Only once A's speed
    // moved (SetStretch): a copy played as recorded would jump. False when it cannot.
    bool Nudge(double seconds);
    // An echo whose repeats come `delay` seconds apart, each `feedback` of the one before, the first `level` of what was
    // thrown. `lowPass`: hertz of the one filter in its loop, 0 for the usual two. After Open.
    void SetEcho(double delay, double feedback, double level = kEchoLevel, double lowPass = 0);
    // From `from` (A's time) on, the deck plays the `length` seconds of A there over and over, kept as the second
    // player's sound of them comes in. After Open, before Align.
    void SetLoop(double from, double length, const std::vector<LoopRoll>& rolls = {});
    // B's stabs and A's dip under them, in A's time, wherever the gains' `gate` is up. After Open.
    void SetGate(const Gate& gate);
    // A's singer turned down from voiceOut.from to voiceOut.to (A's time): TailVoice follows it. After Open.
    void SetVoiceOut(const VoiceOut& voiceOut);
    // A reverb for A, fed as the gains' `reverbSend` says. Stereo only: none on another number of channels. After Open.
    void SetReverb();
    // Effects on both songs from A's time `first` to `last`, each before its song's volume. A's are on it before its speed
    // moves, so that their beats stay its beats; B's count `nextTempo` as it is heard. Stereo only. After Open.
    void SetRemix(const Remix& remix, double nextTempo, double first, double last);
    // The mix is called off: the effects go out now, over 50 ms.
    void EndRemix();
    bool LoopHeld() const;  // all of the loop came in: nothing more of the second player's sound is needed

    // Reached in a straight line a fiftieth of a second from now, at the same instant in both streams. `volume` is
    // the user's volume now: the second player's sound waits a few seconds here, so the deck follows the slider.
    void SetGains(const DeckGains& gains, double volume);
    // The gains along the next moments instead, each `first` seconds from now (in order), in straight lines from one
    // to the next: the mix's thread can stall inside Apple's player (0.37 s on 20/11/2026), and what it gave ahead
    // plays on meanwhile. What a later call gives replaces what is still ahead.
    void SetGainsAhead(const std::vector<std::pair<double, DeckGains>>& points, double volume);

    std::optional<double> Time() const;  // A's time the deck plays; empty until Align, frozen while it starves
    double TailSeconds() const;          // how much of the second player's sound came in since Open
    // The deck's copy against Apple's under a few kilohertz while both play A: -60 is the same sound, a wrong place or
    // a lost block over 0, a level 3 dB off -11.
    double ResidualDb() const;
    // Why the last look at Apple's sound gave no measure, for the journal; empty once one was made.
    std::string Unmeasured() const;
    // Frames by which the copy slid away from Apple's sound since it was found, and the deck went after it: one of the
    // players follows a clock of its own (issue #15). Negative when it slid back.
    std::int64_t FramesFollowed() const;
    // Seconds between the last frame of Apple's stream for A and the first of its stream for B, as heard.
    std::optional<double> SwitchGap() const;
    // Seconds by which Apple's stream is, from its latest blocks, further on than where the deck placed it once its
    // place was known: what the deck does to it is heard that much later. None until both are known.
    std::optional<double> ApartDrift() const;

    // ---- the audio threads

    // Apple's stream, in place. A block of another rate or another number of channels than Open's is left alone, but
    // on the stream Apple's player moves on to (B in Dolby Atmos after a stereo A, or the reverse): that one gets the
    // gains, its place near enough for the curves.
    void ProcessMain(float* samples, size_t frames, int sampleRate, const DeckBlock& block, int channels = 2);
    // The second player's stream, in place: its sound comes in (silence when `silent`), the deck's copy of A goes
    // out. False when what goes out is silence.
    bool ProcessTail(float* samples, size_t frames, int sampleRate, bool silent, const DeckBlock& block,
                     int channels = 2);
    // What the last block ProcessTail sent out was, for Sing (src/win/audio/sing.cpp), which works on it next: what is
    // left of A's voice there (VoiceOutAt, 1 without a voiceOut), and A's time at its end, or -1 when the deck sent no
    // copy of A. Any thread.
    float TailVoice() const { return m_tailVoice.load(std::memory_order_relaxed); }
    double TailTime() const { return m_tailTime.load(std::memory_order_relaxed); }

private:
    enum class Stretch { Off, Warming, On };
    using ChannelState = std::array<double, kMaxChannels>;  // a filter's state, one value per channel

    struct LowShelf {
        ChannelState z1{};
        ChannelState z2{};
        void Run(float* samples, size_t frames, int channels, double low, int sampleRate);
        void Clear();
    };

    // A state-variable filter (Simper's), steady while its cutoff moves. It runs on every chunk once the deck plays
    // A, whatever its amount, so its state is the music's; at 0 its sound is not used, and it comes in and goes out
    // across one chunk, from the dry sound to its own: no click either way. Its cutoff moves from `open` Hz at an
    // amount of 0 to `shut` at 1, evenly in pitch; `q` 0.707 has no resonant peak, and two stages of 0.541 and 1.307
    // make a four-pole Butterworth filter.
    struct Sweep {
        bool highPass = false;
        double open = 20000;
        double shut = 400;
        double q = 0.7071;
        ChannelState ic1{};
        ChannelState ic2{};
        void Run(float* samples, size_t frames, int channels, double from, double to, int sampleRate);
        // The same at cutoffs given in hertz, 0 for none.
        void RunAt(float* samples, size_t frames, int channels, double from, double to, int sampleRate);
        void Filter(float* samples, size_t frames, int channels, double hz, double wetFrom, double wetTo, int sampleRate);
        void Clear();
    };

    // A delay line fed with the deck's A, and with its own repeats: a high-pass and a low-pass in the loop thin each
    // repeat out a little more, so that they leave B's bass alone and fade like a tape echo's.
    struct Echo {
        std::vector<float> line;  // interleaved, exactly the delay long
        size_t at = 0;
        double feedback = 0;
        double level = kEchoLevel;
        double lowPass = 0;   // hertz of the only filter, 0: the two
        ChannelState low{};   // the low-pass's state
        ChannelState base{};  // what the high-pass takes away
        // Adds the echo to `out` (times `scale`), feeding it `in`; send and return move in a line over the chunk.
        // True when what it added is not silence.
        bool Run(const float* in, float* out, size_t frames, int channels, const DeckGains& from, const DeckGains& to,
                 double scale, int sampleRate);
    };

    // How Windows takes one stream: for its last blocks, the frames taken so far (counted from the stream's first
    // frame) and how far that is ahead of the clock.
    struct Feed {
        static constexpr size_t kBlocks = 32;
        std::uint64_t stream = 0;
        std::uint64_t origin = 0;  // the deck's count at the stream's first frame
        std::uint64_t blocks = 0;
        std::array<std::int64_t, kBlocks> taken{};
        std::array<double, kBlocks> ahead{};
        bool Note(const DeckBlock& block, std::uint64_t count, int sampleRate);  // true at a new stream
        bool Settled() const;
        std::int64_t Period() const;
        double Ahead() const;
    };

    struct Point {
        std::int64_t at = 0;  // a frame of the second player's stream
        DeckGains gains;
    };

    bool Audible() const;
    std::optional<std::int64_t> Apart() const;
    DeckGains GainsAt(std::int64_t at) const;
    size_t UntilPoint(std::int64_t at, size_t frames) const;
    bool ReadTail(std::uint64_t from, size_t frames, float* out) const;
    bool ReadSong(std::uint64_t from, size_t frames, float* out) const;
    void LoopFrame(std::uint64_t offset, float* out) const;
    double HeardAt(std::int64_t tailFrame) const;
    void KeepLoop();
    size_t UntilEvent(size_t frames);
    double TakeNudge(size_t frames);
    bool NextTail(size_t frames);
    float Mono(const float* frame) const;  // one frame's channels, averaged
    bool TakeMainBlock(const DeckBlock& block, int sampleRate, int channels);
    void LeaveMainStream();
    void GainMain(float* samples, size_t frames, int sampleRate, int channels, std::uint64_t first);
    void Measure(const float* samples, std::uint64_t mainFrame, size_t frames, double scale);
    void RestartMeasure();
    void Follow();
    double NearestError() const;

    mutable std::mutex m_lock;
    int m_rate = 0;
    int m_channels = 2;
    bool m_open = false;
    std::vector<float> m_tail;  // the second player's sound, a ring of m_hold frames
    size_t m_hold = 0;
    std::uint64_t m_tailFrames = 0;  // frames of its sound kept since Open
    std::uint64_t m_tailSent = 0;    // frames its stream was handed since Open, silent blocks included
    std::vector<float> m_history;    // Apple's last second, mono
    std::uint64_t m_mainFrames = 0;  // frames of Apple's stream since Open
    Feed m_mainFeed;
    Feed m_tailFeed;
    // Apple's stream for B when it is of another kind than A's: its rate (0 while Apple's streams are the deck's
    // kind), its frames counted in the deck's at that rate, and the stream it left, never taken back.
    int m_otherRate = 0;
    double m_otherCarry = 0;
    std::uint64_t m_leftStream = 0;

    bool m_aligned = false;
    // Apple's frame n and the second player's frame n + m_apart leave the speakers together: exactly so for the
    // stream Align measured (m_exact), near enough for the curves on the ones Apple's player makes afterwards, until
    // Windows has taken enough of them to tell (m_apartKnown): a gate's stabs must fall on B's beats.
    std::int64_t m_apart = 0;
    bool m_exact = false;
    bool m_apartKnown = false;
    // Once Apple's player moved on: where the last sounding frame of its stream for A was heard, and how many empty
    // frames its stream for B began with (counted until the first sounding one).
    std::optional<std::int64_t> m_oldEnd;
    std::uint64_t m_emptyEnd = 0;   // empty frames Apple's stream ends with so far
    std::uint64_t m_emptyHead = 0;
    bool m_headCounted = false;
    std::int64_t m_delay = 0;  // Apple's frame n is the second player's frame n + m_delay, the same samples
    double m_cursor = 0;  // the frame of the second player's sound played next; whole while A plays as recorded
    double m_pos = 0;     // A's time there
    double m_scale = 1;   // the second player's samples times this are Apple's, at m_alignVolume
    double m_alignVolume = 1;
    double m_volume = 1;
    std::vector<Point> m_curve;  // the gains over the second player's frames, straight lines between points
    LowShelf m_mainShelf;
    LowShelf m_tailShelf;
    Sweep m_mainSweep;     // B's low-pass
    Sweep m_tailSweep;     // A's high-pass
    Sweep m_mainThin[2];   // the crossover: B's high-pass, in two stages
    Sweep m_tailMuffle[2]; // and A's low-pass
    Sweep m_mainPass[2];   // the curves' low-pass and high-pass, for B
    Sweep m_tailPass[2];   // and for A
    Echo m_echo;
    Reverb m_reverb;
    // The remix: one song's effects, and what they are told, in A's time.
    struct Remixed {
        RemixFx fx;
        RemixSong song;
        double first = 0;
        double last = 0;
        double beatsPerSecond = 0;  // of A's time
        bool started = false;
        bool leaving = false;  // before the end: EndRemix
        size_t after = 0;  // frames since the end: the effects go out, then rest
        // On `frames` frames, over which A's time goes from `from` to `to`.
        void Run(float* samples, size_t frames, double from, double to, int sampleRate);
    };
    Remixed m_mainRemix;
    Remixed m_tailRemix;

    // The loop: the second player's frames from a seam before it to its end, the seam blended into its last frames
    // once all came in, so that the loop's end leads into its start as A led into it.
    std::vector<float> m_loop;
    double m_loopFrom = 0;          // A's time
    size_t m_loopFrames = 0;        // 0: no loop
    size_t m_loopSeam = 0;
    std::int64_t m_loopAt = -1;     // the second player's frame where it starts, once aligned
    size_t m_loopKept = 0;          // frames of m_loop filled
    bool m_loopHeld = false;
    // The rolls: from `from` frames into the loop on, its first `frames` over and over.
    struct Roll {
        std::uint64_t from = 0;
        size_t frames = 0;
    };
    std::vector<Roll> m_rolls;
    Gate m_gate;
    VoiceOut m_voiceOut;
    std::atomic<float> m_tailVoice{1};
    std::atomic<double> m_tailTime{-1};
    // A's time heard with the second player's stream frame m_heardFrame, and how far it moves for each frame after
    // it, as the deck's copy last went out: Apple's stream reads A's time there, for the gate.
    std::int64_t m_heardFrame = 0;
    double m_heardTime = 0;
    double m_heardStep = 0;

    // Apple's sound against the deck's copy one frame earlier, in step and one frame later (Measure).
    std::array<double, 3> m_residualErrors{};
    std::array<double, 2> m_residualCrosses{};  // the errors of two neighbours multiplied: earlier, then later
    std::int64_t m_followed = 0;  // frames the copy slid since it was found, which the deck followed
    double m_residualPower = 0;
    size_t m_residualFrames = 0;
    double m_residualDb = NAN;
    const char* m_unmeasured = "";

    std::unique_ptr<TempoStretch> m_stretch;
    Stretch m_state = Stretch::Off;
    double m_from = 0;
    double m_rateTo = 1;
    double m_glideTo = 0;      // A's time at which its speed is m_rateTo, moving evenly over its time; 0: over the listener's
    std::uint64_t m_rampFrames = 0;
    std::uint64_t m_rampDone = 0;
    std::uint64_t m_feed = 0;  // the frame the stretch takes next, its latency ahead of m_cursor
    double m_feedDebt = 0;     // the part of a frame it is owed
    double m_nudgeLeft = 0;    // frames of A the stretch is still to be given less of (more of, when negative)
    double m_nudgeStep = 0;    // less of them for each frame it gives, until none are left
    std::vector<float> m_dry;
    std::vector<float> m_wet;
    std::vector<float> m_in;
    std::vector<float> m_check;  // Apple's thread: the deck's copy, to compare
};

}  // namespace ampify::automix
