#pragma once

// AutoMix's session: plays one MixPlan with Apple's player, a second player of Ampify's own and the deck that mixes
// them (MixDecks; mix_deck.hpp is the deck).
//
// A few seconds before the mix, the second player starts the current song (A) a little ahead of Apple's player, into
// a stream nobody hears. The deck finds Apple's very samples in it, and Apple's player is armed to leave A for the
// next song (B), at the plan's point of B, without a gap. Just before A's speed starts to move (or before the first
// key when it does not), the deck's copy of A replaces Apple's in a straight crossfade of two identical sounds. Apple's
// player, now silent, moves on to B; the deck plays the plan's volumes, lows and speed until A is gone, and the second
// player goes. Anything unexpected (pause, seek, skip, a changed queue) brings the sound back to Apple's player alone.
//
// Tick() runs on one thread, every 10 ms or so while Active(); Start, Cancel and GetStatus may come from any thread.

#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mix_deck.hpp"
#include "mix_plan.hpp"

namespace ampify::automix {

// The platform's side: Apple's player (A, then B), the second player and the deck. Times in seconds of each song.
class MixDecks {
public:
    virtual ~MixDecks() = default;
    virtual std::optional<double> MainTime() = 0;  // the song Apple's player plays now
    virtual std::string NextItem() = 0;            // the song Apple's queue plays next, empty if none
    virtual bool MainOnNext() = 0;                 // Apple's player moved on to the song the plan is for
    // The second player, playing the current song into a stream of its own, and the deck open for `plan`.
    virtual bool StartGhost(const MixPlan& plan) = 0;
    virtual std::optional<double> GhostTime() = 0;  // the second player's own clock
    virtual bool GhostCaptured() = 0;               // its sound reaches the deck, and only the deck
    virtual void SeekGhost(double to) = 0;
    virtual void StopGhost() = 0;                     // and the deck closes
    virtual std::optional<DeckStep> Align() = 0;      // the deck finds Apple's samples in the second player's sound
    virtual std::optional<double> HeardTime() = 0;    // A's time in the deck's copy; stands still when it starves
    virtual double CopyErrorDb() = 0;                 // the deck's copy against Apple's, NAN while unknown
    // Seconds between A's last sample and B's first in Apple's player, counted in samples; none until it is known.
    virtual std::optional<double> SwitchGap() = 0;
    virtual void SetGains(const DeckGains& gains) = 0;
    // The gains along the next moments, each at its seconds from now (MixDeck::SetGainsAhead).
    virtual void SetGainsAhead(const std::vector<std::pair<double, DeckGains>>& points) = 0;
    // A stops at aEnd and B takes over at bAt, gaplessly, on `bPace` to its own speed.
    virtual bool ArmSwitch(double aEnd, double bAt, Pace bPace) = 0;
    // Armed, Apple's player falls silent at once (a Dolby Atmos A, as B is made ready, 16/12/2026): the deck must
    // carry A before the switch is armed, and a cut cannot be made.
    virtual bool ArmingSilencesA() { return false; }
    // Undoes ArmSwitch: A gets its own end back. With rewindNext, B goes back to its start, even if it already plays
    // (the user skipped to it before the switch).
    virtual void Disarm(bool rewindNext) = 0;
    // Leaves the armed switch to Apple's player, without the mix: A fades out from `fadeFrom` to `fadeTo` (A's times)
    // and ends at the plan's point, and B starts from its own start. Taking A's end back while it plays empties
    // Apple's sound for a tenth of a second (issue #15), a cut does not; B from the plan's point sounded like a skip.
    virtual void KeepSwitch(double fadeFrom, double fadeTo) = 0;
    // Seconds the sound is held back after the deck (Sing's studio mode): the second player plays on that long after
    // the mix, so that the end of A's fade it carried is heard.
    virtual double SoundHeldBack() { return 0; }
    // The second player paused, its stream kept for about 5 s: what is held back of A or an echo plays out there even
    // where the song ends first (a playing second player's stream stops a second after the end of the song).
    virtual void QuietGhost() {}
    // Its stream ends with A even so (Dolby Atmos): the mix must be over before (SpatialEndRoom).
    virtual bool GhostStreamEndsWithA() { return false; }
    // The second player slowed to a crawl, its sound no longer needed: its stream lasts for a loop longer than a pause.
    virtual void SlowGhost() {}
    // Both songs changing speed (MixPlan::glideTo): a song whose mix broke off brought to its own speed soon.
    virtual void SettleNext() {}
    virtual bool LoopHeld() { return false; }  // the deck keeps all of the plan's loop
    // What is held back of A goes at once, after a short fade: the user moved on (a pause, a skip, a seek).
    virtual void DropHeldBack() {}
    // The mix is called off while it is heard: its remix goes out, ahead of what Gain gives back.
    virtual void EndRemix() {}
    // A set `seconds` further back (on, when negative) over a second, at the same pitch: MixDeck::Nudge.
    virtual bool Nudge(double seconds) { return false; }
    // Seconds by which Apple's stream is heard later than where the deck placed it (MixDeck::ApartDrift).
    virtual std::optional<double> ApartDrift() { return std::nullopt; }
};

enum class Phase { Idle, Waiting, Preparing, Aligning, Ready, TakingOver, Mixing, Recovering, Done, Failed };

std::string_view PhaseName(Phase phase);

struct Status {
    Phase phase = Phase::Idle;
    std::string next;           // the song of the plan
    std::string reason;         // why it failed or was cancelled
    double copyErrorDb = NAN;   // the deck's copy of A against Apple's, last measure: -60 is the same sound
    double leadSeconds = NAN;   // how far ahead of the deck's reading the second player runs
    double switchLagMs = NAN;   // once mixing, how far the next song is behind the plan, counted in samples
    double driftMs = NAN;       // at the last key, how much later Apple's stream is heard than the deck counts
    double switchIn = NAN;      // while Apple's player is on A: seconds until it goes to the next song
    double heardFor = NAN;      // seconds the mix is heard after that switch: to the last key, then the echo's repeats
    int seeks = 0;              // seeks of the second player for this plan
    bool cutOnPlan = false;     // failed before anything of it was heard: Apple's player cuts to B on the plan's point
};

inline constexpr const char* kUncheckedCopy = "the second player's copy could not be checked";
inline constexpr const char* kDriftedCopy = "the second player drifted";
inline constexpr double kMixShownAhead = 6;  // seconds before Apple's switch the mix may show, at most

// A mix called off before it is heard fades A out over its last seconds before Apple's cut (MixDecks::KeepSwitch).
inline constexpr double kCallOffFade = 1.5;
inline constexpr double kCallOffFadeEnd = 0.1;  // ends this long before the cut: Windows' gain ramp lags about that
inline constexpr double kCallOffHold = 1.0;     // silent this long past its end at most, should Apple's player not cut

// The gain of Apple's stream `written` seconds into it, for a fade from `from` to `to` (seconds of the same count).
inline double CallOffGain(double written, double from, double to) {
    if (written <= from || written >= to + kCallOffHold) return 1;
    if (written >= to) return 0;
    return 1 - (written - from) / (to - from);
}

// Whether Apple's progress line shows the mix (src/win/theme/mix_glow.cpp). Apple's player goes to the next song as the mix
// begins: from as long before the switch as the mix is heard after it (kMixShownAhead at most), the old song's line
// shows it as the new one's does, as on the iPhone; through a recovery once `mixed`, to the end.
bool MixShown(const Status& status, bool mixed);

class MixSession {
public:
    // The second player starts this long, plus the lead the plan needs, before the deck takes A.
    static constexpr double kPrepareLead = 8;
    static constexpr double kSettle = 0.4;           // the deck looks for Apple's sound this long after a seek
    static constexpr double kRetry = 0.25;           // and again this long after a search that found nothing
    static constexpr double kRelook = 0.5;           // a copy found but unmeasured this long: its place was lost
    static constexpr int kMaxSeeks = 4;
    static constexpr double kLeadSlack = 0.5;        // the lead may miss what the plan needs by this much
    // Above this the two copies are not the same sound in step. Two players half a frame apart measure -21.6 dB at
    // worst (bright music, 20/11/2026), at any rate since the deck's band follows it (issue #15); -12 let a copy at
    // -14.6 on air (issue #10, 29/11/2026), 1.5 dB off or a frame out.
    static constexpr double kMaxCopyErrorDb = -18;
    static constexpr double kTakeOverLead = 0.3;     // the copies of A cross this long before A must be the deck's
    // The copy must be proven this long before the switch at the latest, so that a mix called off has room for A's
    // fade: kCallOffFade and kCallOffFadeEnd, and the 0.15 s Apple's player writes ahead of its time.
    static constexpr double kCallOffLead = 2.0;
    static constexpr double kTakeOverSeconds = 0.1;
    static constexpr double kRecoverSeconds = 0.3;
    static constexpr double kQuickRecoverSeconds = 0.05;  // the user paused or skipped: no tail
    static constexpr double kEchoFadeSeconds = 1;  // an echo still ringing is faded out over its last second
    static constexpr double kGhostStartTimeout = 8;
    // Apple's player starts the next song this long after its switch point, so B is sought this much further.
    // Measured on 12/11/2026 in the recorded sound: 60 or 70 ms. Counted again at each mix.
    static constexpr double kSwitchDelay = 0.065;
    // Of that, what the streams do not show: on every mix recorded, and for every point B was sent to, B sounded
    // 30.0 ms later than the silence between the two streams and at the head of the new one add up to.
    static constexpr double kUnseenDelay = 0.03;

    explicit MixSession(MixDecks& decks) : m_decks(decks) {}

    // Takes a plan: empty when accepted, else why not. A plan whose mix has not begun is replaced.
    std::string Start(const MixPlan& plan, double aDuration, double bDuration);
    // Drops the plan; the sound goes back to Apple's player alone, at once when `quick`. Any time, any thread.
    void Cancel(const std::string& reason, bool quick = false);
    void Tick(double now);        // now: a steady clock, seconds
    bool Active() const;          // Tick is needed
    double TickInterval() const;  // seconds until the next Tick is useful
    Status GetStatus() const;

private:
    void Enter(Phase phase, double now);
    void Gain(const DeckGains& gains);
    void GainAhead(double heard);  // the plan's gains from A's time `heard` on, for the next moments
    void Fail(const std::string& reason, double now, bool quick = false);
    void CutOnPlan(const std::string& reason, double now);  // a failure of the copy, the switch left armed
    void SeekNow(double aTime, double now);
    void TickLocked(double now);
    double TakeAt() const;
    bool LeadFits(double lead) const;
    void TickAligning(double now, double aTime);
    void TickProving(double now, double aTime);
    bool Arm(double now);
    void TickReady(double now, double aTime);
    void TickCutWaiting(double now, double aTime);
    void TickCutReady(double now, double aTime);
    void LearnSwitchDelay();
    bool SwitchedOnPlan();  // Apple's player moved to B at the plan's point, not before (a skip)
    void LetGo();           // the second player stops and Apple's player is left as it plays
    // The mix's sound is all given: true once what is held back, and the echo still ringing, were heard too.
    bool HeldBackPlayed(double now);
    double LeftToPlay() const;  // seconds of that
    void QuietGhostIfShort();   // pauses the second player if it would reach the end of A before that
    void FadeEcho(double now);

    MixDecks& m_decks;
    mutable std::mutex m_lock;
    MixPlan m_plan;
    Status m_status;
    std::optional<std::string> m_cancel;  // asked by Cancel, done by the next Tick
    bool m_cancelQuick = false;
    bool m_ghostOn = false;
    bool m_armed = false;
    bool m_found = false;  // in step while aligning: the deck's copy is waited for before Apple's player is armed
    bool m_lagMeasured = false;
    double m_phaseSince = -1;
    double m_lastSeek = 0;
    double m_wantedLead = 0;  // what the last seek aimed for
    double m_latency = 0.1;   // how far behind its target a seek lands, learned
    double m_switchDelay = kSwitchDelay;  // how late Apple's player starts B after the switch, learned
    std::vector<double> m_switchDelays;   // the last ones measured, oldest first
    double m_armedDelay = 0;  // the delay B was sought for in this plan
    double m_lastCheck = 0;
    double m_lastAlign = 0;   // when the deck last looked for Apple's sound
    double m_lastA = NAN;
    double m_lastAMoved = -1;
    double m_lastAOnA = NAN;       // a cut's A time, last seen while Apple's player was still on A
    double m_lastGhost = NAN;      // the second player's clock at the last tick, while it starts
    double m_lastHeard = NAN;
    double m_lastHeardMoved = -1;  // while the deck's copy is heard, when its time last moved
    double m_endSince = -1;        // when the mix's sound was all given, while what is held back plays out
    bool m_heldDropped = false;    // what was held back was let go: nothing to wait for
    bool m_ghostQuiet = false;     // the second player was paused, its stream kept
    bool m_ghostSlow = false;      // it crawls while the deck plays the loop it holds
    double m_aDuration = 0;        // A's length, 0 when unknown
    DeckGains m_gains;             // last gains set
    DeckGains m_recoverFrom;
    double m_recoverSeconds = kRecoverSeconds;
};

}  // namespace ampify::automix
