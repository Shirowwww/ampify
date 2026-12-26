#include <cmath>
#include <string>
#include <vector>

#include "../../src/core/automix/mix_plan.hpp"
#include "../../src/core/automix/mix_session.hpp"
#include "../test.hpp"

using namespace ampify::automix;

namespace {

// Apple's player, the second player and the deck, simulated on a clock the test moves. A seek of the second player
// lands `latency` behind its target, as measured in Apple Music on 12/11/2026; the deck finds Apple's sound in the
// second player's as soon as it is asked, unless the test says the song is silent.
class FakeDecks : public MixDecks {
public:
    double t = 0;         // the test's clock
    double aOrigin = 80;  // A's time at t = 0
    std::string next = "B";
    MixPlan plan;
    bool armed = false;
    double armEnd = 0, armAt = 0;
    int disarms = 0;
    int rewinds = 0;        // disarms that sent B back to its start
    int kept = 0;           // switches left to Apple's player by a failed mix
    double fadeFrom = NAN, fadeTo = NAN;  // A's fade out before that switch
    double keptAt = NAN;                  // A's time when it was left
    double freezeAt = -1;   // the deck starves at this test time
    bool switched = false;
    double switchClock = 0;
    double bLate = MixSession::kSwitchDelay;  // how far behind its point B comes in: Apple's player, as measured
    double switchStall = 0;  // Apple's player stuck this long at A's end before it moves on to B
    bool ghostOn = false;
    bool captured = true;  // the second player's stream is seen
    bool silent = false;   // nothing to recognise: Align finds nothing
    bool aligned = false;
    double copyError = -60;
    double foundAgainLead = -1;  // from 0 on: the next search finds a copy in step, this far ahead
    double foundAgainError = -60;  // and the copy error the deck then measures
    double measuredFrom = 0;       // the deck has no measure of its copy before this test time
    double ghostStartClock = 0, ghostAnchorClock = 0, ghostAnchorTime = 0;
    std::vector<double> latencies = {0.096, 0.102, 0.105, 0.1001, 0.0996};
    size_t seekCount = 0;
    int aligns = 0;
    std::vector<DeckGains> gains;  // every SetGains
    std::vector<std::pair<double, DeckGains>> ahead;  // the last SetGainsAhead
    double aheadHeard = -1;                           // the deck's A then
    std::vector<double> nudges;                       // every Nudge
    int stops = 0;
    double stoppedAt = -1;  // the test's clock at the last StopGhost
    double heldBack = 0;    // what Sing holds back after the deck
    double endsWithA = -1;  // Dolby Atmos: A's end, where the second player's stream and the deck's sound stop
    int quiets = 0;         // QuietGhost calls
    int slows = 0;          // SlowGhost calls
    double quietAt = -1;    // the second player's time at the last one
    int drops = 0;          // DropHeldBack calls
    int remixesEnded = 0;   // EndRemix calls
    bool loopHeld = false;  // the deck keeps all of the plan's loop
    std::vector<double> gainClock;  // the test's clock at every SetGains

    double ATime() const { return aOrigin + t; }

    std::optional<double> MainTime() override {
        if (armed && !switched && ATime() >= armEnd + switchStall) {
            switched = true;
            switchClock = armEnd - aOrigin + switchStall;
        }
        if (switched) return armAt + (t - switchClock) - bLate;
        if (armed && ATime() >= armEnd) return armEnd;  // stuck at A's end
        return ATime();
    }
    std::string NextItem() override { return switched ? std::string() : next; }
    bool MainOnNext() override {
        MainTime();
        return switched;
    }
    bool StartGhost(const MixPlan& forPlan) override {
        plan = forPlan;
        ghostOn = true;
        aligned = false;
        ghostStartClock = t + 0.3;  // the first start buffers
        ghostAnchorClock = ghostStartClock;
        ghostAnchorTime = 0;
        return true;
    }
    std::optional<double> GhostTime() override {
        if (!ghostOn) return std::nullopt;
        if (t < ghostStartClock) return 0.0;
        return ghostAnchorTime + (t - ghostAnchorClock) * (slows > 0 ? 0.1 : 1);
    }
    bool GhostCaptured() override { return ghostOn && captured && t >= ghostStartClock; }
    void SeekGhost(double to) override {
        double late = latencies[seekCount++ % latencies.size()];
        ghostAnchorClock = t;
        ghostAnchorTime = to - late;
        aligned = false;
    }
    void StopGhost() override {
        ghostOn = aligned = false;
        stops++;
        stoppedAt = t;
    }
    double SoundHeldBack() override { return heldBack; }
    void QuietGhost() override {
        quiets++;
        quietAt = GhostTime().value_or(-1);
    }
    void SlowGhost() override {
        ghostAnchorTime = GhostTime().value_or(0);
        ghostAnchorClock = t;
        slows++;
    }
    bool GhostStreamEndsWithA() override { return endsWithA > 0; }
    void DropHeldBack() override { drops++; }
    void EndRemix() override { remixesEnded++; }
    bool LoopHeld() override { return loopHeld; }
    std::optional<DeckStep> Align() override {
        aligns++;
        if (foundAgainLead >= 0) {
            aligned = true;
            copyError = foundAgainError;
            return DeckStep{foundAgainLead, 1};
        }
        std::optional<double> ghost = GhostTime();
        if (!ghost || silent || *ghost <= ATime()) return std::nullopt;
        // Sent ahead, the second player has not yet played what Apple's player plays now.
        if (t - ghostAnchorClock < *ghost - ATime()) return std::nullopt;
        aligned = true;
        return DeckStep{*ghost - ATime(), 1};
    }
    // The deck's copy of A: Apple's own time until A's speed starts to move, then the plan's ramp, then its rate.
    std::optional<double> HeardTime() override {
        if (!aligned) return std::nullopt;
        if (endsWithA > 0 && freezeAt < 0 && GhostTime().value_or(0) >= endsWithA) freezeAt = t;
        const double clock = freezeAt >= 0 && t > freezeAt ? freezeAt : t;
        const double from = CarryFrom(plan);
        const double since = aOrigin + clock - from;
        if (since <= 0 || !Stretches(plan)) return aOrigin + clock;
        const double ramp = RampSeconds(plan);
        if (since < ramp) return from + since + (plan.rate - 1) * since * since / (2 * ramp);
        return plan.keys.front().at + (since - ramp) * plan.rate;
    }
    double CopyErrorDb() override { return aligned && t >= measuredFrom ? copyError : NAN; }
    std::optional<double> SwitchGap() override {  // what the streams show of it
        return switched ? std::optional<double>(bLate - MixSession::kUnseenDelay) : std::nullopt;
    }
    void SetGains(const DeckGains& set) override {
        gains.push_back(set);
        gainClock.push_back(t);
    }
    bool Nudge(double seconds) override {
        nudges.push_back(seconds);
        return true;
    }
    void SetGainsAhead(const std::vector<std::pair<double, DeckGains>>& points) override {
        SetGains(points.front().second);
        ahead = points;
        aheadHeard = HeardTime().value_or(-1);
    }
    bool ArmSwitch(double aEnd, double bAt, Pace bPace) override {
        armPace = bPace;
        armed = true;
        armEnd = aEnd;
        armAt = bAt;
        armedClock = t;
        mainAtArm = gains.empty() ? 1 : gains.back().main;
        return true;
    }
    bool silencesA = false;  // armed, Apple's player falls silent (a Dolby Atmos song)
    double armedClock = -1;  // the test's clock at the last ArmSwitch
    Pace armPace;            // the speed B was to come in at then
    int settles = 0;         // SettleNext calls
    void SettleNext() override { settles++; }
    double mainAtArm = -1;   // Apple's gain then
    bool ArmingSilencesA() override { return silencesA; }
    void Disarm(bool rewindNext) override {
        armed = false;
        disarms++;
        if (!rewindNext) return;
        rewinds++;
        if (switched) {  // B already plays: from its start again
            armAt = 0;
            bLate = 0;
            switchClock = t;
        }
    }
    // Still armed: Apple's player switches on its own, A faded out before, B from its start.
    void KeepSwitch(double from, double to) override {
        kept++;
        fadeFrom = from;
        fadeTo = to;
        keptAt = ATime();
        armAt = 0;
    }
    // The queue moved on: a new A at 80 s, nothing armed, no second player.
    void Reset() {
        aOrigin = 80 - t;
        switched = armed = ghostOn = aligned = false;
        gains.clear();
    }
    bool ApplesAlone() const {
        if (gains.empty()) return true;
        const DeckGains& last = gains.back();
        return last.main == 1 && last.tail == 0 && last.mainLow == 1 && last.tailLow == 1 && last.mainFilter == 0 &&
               last.tailFilter == 0 && last.mainThin == 0 && last.tailMuffle == 0;
    }
    bool NothingHeard() const {
        for (const DeckGains& set : gains) {
            if (set.tail != 0 || set.main != 1) return false;
        }
        return true;
    }
};

MixPlan Plan() {
    MixPlan plan;
    plan.next = "B";
    plan.bStart = 30;
    plan.keys = {{100, 1, 0}, {108, 0, 1}};
    return plan;
}

// A at 110 goes straight to B at 2 s: no overlap.
MixPlan CutPlan() {
    MixPlan plan;
    plan.next = "B";
    plan.bStart = 2;
    plan.keys = {{110, 1, 0}, {110, 0, 1}};
    return plan;
}

// An echo thrown on A's last two seconds of the mix: 0.5 s between repeats, each half the one before, eight repeats
// until they are 40 dB down, so 4 s of them, 2 s after the last key.
MixPlan EchoPlan() {
    MixPlan plan = Plan();
    plan.echo = {104, 106, 0.5, 0.5};
    return plan;
}

// A's bar from 102 to 104 over and over, while B comes in and A goes, past the end of A at 106.
MixPlan LoopPlan() {
    MixPlan plan = Plan();
    plan.keys = {{100, 1, 0}, {104, 1, 1}, {112, 0, 1}};
    plan.loop = {102, 2};
    return plan;
}

// B in stabs on every half second from 101 while A plays on in full, A dipping a third under each, until the drop at
// 104, where B comes in whole with its bass.
MixPlan GatePlan() {
    MixPlan plan = Plan();
    plan.keys = {{100, 1, 0, 1, 0}, {101, 1, 1, 1, 0}, {104, 1, 1, 0, 1}, {108, 0, 1, 0, 1}};
    plan.gate = {{101, 101.5, 102, 102.5, 103, 103.5}, 0.25, 0.3, 104};
    return plan;
}

// LoopPlan's bar from 102, rolled to its first half from 106 (two turns of it), then to its first quarter from 107.
MixPlan RollPlan() {
    MixPlan plan = LoopPlan();
    plan.loop.rolls = {{106, 1}, {107, 0.5}};
    return plan;
}

// Runs the session in 10 ms steps until it rests or the test's clock reaches `until`.
void Run(MixSession& session, FakeDecks& decks, double until) {
    while (decks.t < until && session.Active()) {
        session.Tick(decks.t);
        decks.t += 0.01;
    }
}

bool NoJump(const std::vector<DeckGains>& gains, double step) {
    for (size_t i = 1; i < gains.size(); i++) {
        if (std::abs(gains[i].main - gains[i - 1].main) > step) return false;
        if (std::abs(gains[i].tail - gains[i - 1].tail) > step) return false;
    }
    return true;
}

// A crossover: both songs at full volume, B in from its top, A muffled down to its bass and gone at 108.
MixPlan CrossoverPlan() {
    MixPlan plan = Plan();
    plan.keys = {{100, 1, 0, 1, 1, 0, 0, 0, 1}, {104, 1, 1, 1, 1, 0, 0, 0.6, 0.3}, {108, 0, 1, 1, 1, 0, 0, 0.6, 0}};
    return plan;
}

}  // namespace

TEST_CASE(AutoMix_GainsKeepTheirPowerAcrossACrossfade) {
    std::vector<GainKey> keys = {{10, 1, 0}, {20, 0, 1}};
    Gains before = GainsAt(keys, 5);
    CHECK(before.a == 1 && before.b == 0);
    Gains middle = GainsAt(keys, 15);
    CHECK_NEAR(middle.a, std::sqrt(0.5), 1e-9);
    CHECK_NEAR(middle.b, std::sqrt(0.5), 1e-9);
    for (double at = 10; at <= 20; at += 0.5) {
        Gains g = GainsAt(keys, at);
        CHECK_NEAR(g.a * g.a + g.b * g.b, 1.0, 1e-9);
        CHECK(g.aLow == 1 && g.bLow == 1);  // keys without lows leave both basses alone
    }
    Gains after = GainsAt(keys, 25);
    CHECK(after.a == 0 && after.b == 1);
}

TEST_CASE(AutoMix_GainsStartAndStopWithoutACorner) {
    std::vector<GainKey> keys = {{0, 1, 0}, {10, 0, 1}};
    // smoothstep: the curve barely moves near both ends
    CHECK(GainsAt(keys, 0.1).a > 0.999);
    CHECK(GainsAt(keys, 9.9).b > 0.999);
}

TEST_CASE(AutoMix_TheLowsOfBothSongsSwapBetweenKeys) {
    std::vector<GainKey> keys = {{0, 1, 0, 1, 0}, {4, 1, 1, 1, 0}, {6, 1, 1, 0, 1}, {10, 0, 1, 0, 1}};
    CHECK(GainsAt(keys, 2).aLow == 1);
    CHECK(GainsAt(keys, 2).bLow == 0);
    Gains middle = GainsAt(keys, 5);
    CHECK_NEAR(middle.aLow, 0.5, 1e-9);
    CHECK_NEAR(middle.bLow, 0.5, 1e-9);
    CHECK(GainsAt(keys, 8).aLow == 0);
    CHECK(GainsAt(keys, 8).bLow == 1);
}

TEST_CASE(AutoMix_TheFiltersSweepBetweenKeys) {
    // B comes in muffled and opens up while A thins out.
    std::vector<GainKey> keys = {{0, 1, 0, 1, 1, 0, 1}, {10, 0, 1, 1, 1, 1, 0}};
    CHECK(GainsAt(keys, -1).aFilter == 0);
    CHECK(GainsAt(keys, -1).bFilter == 1);
    Gains middle = GainsAt(keys, 5);
    CHECK_NEAR(middle.aFilter, 0.5, 1e-9);
    CHECK_NEAR(middle.bFilter, 0.5, 1e-9);
    CHECK(GainsAt(keys, 9.9).aFilter > 0.999);  // along the same smoothstep as the volumes
    CHECK(GainsAt(keys, 11).aFilter == 1);
    CHECK(GainsAt(keys, 11).bFilter == 0);
    CHECK(GainsAt({{0, 1, 0}, {10, 0, 1}}, 5).aFilter == 0);  // keys without filters leave both songs open
    CHECK(GainsAt({{0, 1, 0}, {10, 0, 1}}, 5).bFilter == 0);
}

TEST_CASE(AutoMix_TheCrossoverMovesBetweenKeys) {
    // B comes in from its top (a high-pass shut) and A leaves muffled (a low-pass coming down), both at full volume.
    std::vector<GainKey> keys = {{0, 1, 1, 1, 1, 0, 0, 0, 1}, {10, 1, 1, 1, 1, 0, 0, 1, 0}, {10.3, 0, 1, 1, 1, 0, 0, 1, 0}};
    CHECK(GainsAt(keys, -1).bThin == 1);
    CHECK(GainsAt(keys, -1).aMuffle == 0);
    Gains middle = GainsAt(keys, 5);
    CHECK_NEAR(middle.bThin, 0.5, 1e-9);
    CHECK_NEAR(middle.aMuffle, 0.5, 1e-9);
    CHECK(middle.a == 1);
    CHECK(middle.b == 1);
    // In a straight line, not along the volumes' smoothstep: a sweep of a key a beat never stops on each beat.
    CHECK_NEAR(GainsAt(keys, 2.5).bThin, 0.75, 1e-9);
    CHECK_NEAR(GainsAt(keys, 2.5).aMuffle, 0.25, 1e-9);
    CHECK(GainsAt(keys, 11).bThin == 0);
    CHECK(GainsAt(keys, 11).aMuffle == 1);
    CHECK(GainsAt({{0, 1, 0, 1, 1, 0, 0}, {10, 0, 1, 1, 1, 0, 0}}, 5).bThin == 0);  // shorter keys leave it open
}

TEST_CASE(AutoMix_CheckWantsBOutOfTheCrossoverAtTheEnd) {
    MixPlan plan = Plan();
    plan.keys.front().bThin = 1;
    plan.keys.back().aMuffle = 1;
    CHECK(Check(plan, 200, 200).empty());  // B from its top at first, A muffled at the end
    plan.keys.back().bThin = 0.1;
    CHECK(!Check(plan, 200, 200).empty());  // but B whole once A is gone
    plan = Plan();
    plan.keys.front().aMuffle = 1.2;
    CHECK(!Check(plan, 200, 200).empty());
    plan.keys.front().aMuffle = NAN;
    CHECK(!Check(plan, 200, 200).empty());
}

TEST_CASE(AutoMix_CheckRefusesPlansThatCannotBePlayed) {
    CHECK(Check(Plan(), 200, 200).empty());
    MixPlan plan = Plan();
    plan.keys.back() = {108, 0.2, 1};
    CHECK(!Check(plan, 200, 200).empty());  // A must be gone at the end
    plan = Plan();
    plan.keys.front() = {100, 1, 0.3};
    CHECK(!Check(plan, 200, 200).empty());  // B comes in from silence
    plan = Plan();
    plan.keys = {{108, 1, 0}, {100, 0, 1}};
    CHECK(!Check(plan, 200, 200).empty());  // keys out of order
    plan = Plan();
    plan.keys.back().at = 170;
    CHECK(!Check(plan, 200, 200).empty());  // longer than a minute
    CHECK(!Check(Plan(), 105, 200).empty());  // A ends during the mix
    // The second player runs ahead of what is heard and is paused a little before A's end: the mix may end there.
    CHECK(!Check(Plan(), 108 + kGhostEndMargin - 0.01, 200).empty());
    CHECK(Check(Plan(), 108 + kGhostEndMargin + 0.01, 200).empty());
    plan = Plan();
    plan.rate = 1.03;
    plan.rateFrom = 92;
    CHECK(!Check(plan, 108 + kGhostEndMargin + 0.01, 200).empty());  // the stretch reads A a little further on
    CHECK(Check(plan, 108 + kGhostEndMargin + 0.4, 200).empty());
    CHECK(!Check(Plan(), 200, 35).empty());   // B ends during the mix
    plan = Plan();
    plan.next.clear();
    CHECK(!Check(plan, 200, 200).empty());
    plan = Plan();
    plan.bStart = -1;
    CHECK(!Check(plan, 200, 200).empty());
    plan = Plan();
    plan.keys.back().bLow = 0.5;
    CHECK(!Check(plan, 200, 200).empty());  // B must have its lows back at the end
    plan = Plan();
    plan.keys.front().aLow = 1.5;
    CHECK(!Check(plan, 200, 200).empty());
    plan = Plan();
    plan.keys.front().bFilter = 1;
    plan.keys.back().aFilter = 1;
    CHECK(Check(plan, 200, 200).empty());  // B muffled at first, A thin at the end
    plan.keys.back().bFilter = 0.2;
    CHECK(!Check(plan, 200, 200).empty());  // but B must be open once A is gone
    plan = Plan();
    plan.keys.front().aFilter = -0.1;
    CHECK(!Check(plan, 200, 200).empty());
    plan.keys.front().aFilter = NAN;
    CHECK(!Check(plan, 200, 200).empty());
}

TEST_CASE(AutoMix_CheckKeepsTheStretchWithinWhatSoundsRight) {
    MixPlan plan = Plan();
    plan.rate = 1.06;
    plan.rateFrom = 92;
    CHECK(Check(plan, 200, 200).empty());
    plan.rate = 1.1;
    CHECK(Check(plan, 200, 200).empty());  // the bounds themselves are allowed
    plan.rate = 0.9;
    CHECK(Check(plan, 200, 200).empty());
    plan.rate = 1.2;
    CHECK(!Check(plan, 200, 200).empty());  // more than 10 %
    plan.rate = 1.06;
    plan.rateFrom = 100;
    CHECK(!Check(plan, 200, 200).empty());  // no time to reach the rate
    plan.rateFrom = 60;
    CHECK(!Check(plan, 200, 200).empty());  // a ramp of 40 s
    plan.rate = 1;  // as recorded: rateFrom says nothing
    CHECK(Check(plan, 200, 200).empty());
}

TEST_CASE(AutoMix_AStretchedPlanKnowsWhereBothSongsAre) {
    MixPlan plan = Plan();
    plan.rate = 1.05;
    plan.rateFrom = 92;
    CHECK(CarryFrom(plan) == 92);
    // 8 s of A at 1.025 on average: 7.805 s for the listener, which Apple's player, still at 1, spends on A too
    CHECK_NEAR(RampSeconds(plan), 8 / 1.025, 1e-9);
    CHECK_NEAR(SwitchTime(plan), 92 + 8 / 1.025, 1e-9);
    // 4.2 s of A at 1.05 are 4 s of B
    CHECK_NEAR(NextTimeAt(plan, 104.2), 34, 1e-9);
    // a faster A eats the second player's lead: 0.05 times the 15.4 s the deck plays it for
    CHECK(LeadFor(plan) > LeadFor(Plan()) + 0.7);
    CHECK(HoldFor(plan) > LeadFor(plan));
    plan.rate = 0.95;  // a slower A leaves more waiting in the deck instead
    CHECK(HoldFor(plan) > HoldFor(Plan()) + 0.7);
    CHECK(CarryFrom(Plan()) == 100);
    CHECK(SwitchTime(Plan()) == 100);
}

TEST_CASE(AutoMix_ThePlanReadsFromTheScriptsObject) {
    std::optional<ampify::Json> json =
        ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[104,0.8,0.6],[108,0,1]]})");
    REQUIRE(json.has_value());
    std::string error;
    std::optional<MixPlan> plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(plan->next == "B");
    CHECK(plan->keys.size() == 3);
    CHECK(plan->keys[1].b == 0.6);
    CHECK(plan->keys[1].aLow == 1);
    CHECK(plan->rate == 1);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[1,2]]})"), &error));
    CHECK(!error.empty());
    json = ampify::Json::Parse(
        R"({"next":"B","bStart":30,"rate":1.04,"rateFrom":92,"keys":[[100,1,0,1,0],[108,0,1,0,1]]})");
    REQUIRE(json.has_value());
    plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(plan->rate == 1.04);
    CHECK(plan->rateFrom == 92);
    CHECK(plan->keys[0].bLow == 0);
    CHECK(plan->keys[1].aLow == 0);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0,1]]})"), &error));
    json = ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0,1,1,0,0.8],[108,0,1,1,1,0.6,0]]})");
    REQUIRE(json.has_value());
    plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(plan->keys[0].bFilter == 0.8);
    CHECK(plan->keys[1].aFilter == 0.6);
    CHECK(plan->keys[0].aLow == 1);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0,1,1,0]]})"), &error));
    json = ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0,1,1,0,0.2,0,0.9],[108,0,1,1,1,0.5,0,0.7,0]]})");
    REQUIRE(json.has_value());
    plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(plan->keys[0].bThin == 0.9);
    CHECK(plan->keys[0].bFilter == 0.2);
    CHECK(plan->keys[1].aMuffle == 0.7);
    CHECK(plan->keys[1].aFilter == 0.5);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0,1,1,0,0,0]]})"), &error));
    json = ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],
        "echo":{"from":104,"to":106,"delay":0.5,"feedback":0.5},"loop":{"from":102,"length":2}})");
    REQUIRE(json.has_value());
    plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(plan->echo.from == 104 && plan->echo.to == 106 && plan->echo.delay == 0.5 && plan->echo.feedback == 0.5);
    CHECK(plan->echo.level == kEchoLevel);  // not given: the level every echo had
    CHECK(plan->loop.from == 102 && plan->loop.length == 2);
    CHECK(Echoes(*plan) && Loops(*plan));
    plan = PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]]})"), &error);
    REQUIRE(plan.has_value());
    CHECK(!Echoes(*plan) && !Loops(*plan));
    CHECK(!PlanFromJson(*ampify::Json::Parse(
                            R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"echo":{"from":104,"delay":0.5}})"),
                        &error));
    CHECK(error.find("echo") != std::string::npos);
    auto withLevel = [&](const char* level) {
        return PlanFromJson(*ampify::Json::Parse(std::string(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],)") +
                                                 R"("echo":{"from":104,"to":106,"delay":0.5,"feedback":0.5,"level":)" +
                                                 level + "}}"),
                            &error);
    };
    plan = withLevel("1.2");
    REQUIRE(plan.has_value());
    CHECK(plan->echo.level == 1.2);
    CHECK(!withLevel("\"loud\""));
    CHECK(error.find("level") != std::string::npos);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"loop":2})"),
                        &error));
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"rate":"fast","keys":[]})"), &error));
}

// Sing's studio mode plays everything 1.3 s late: the second player carries A that much longer after the last key,
// or the end of A's fade, still held back, would be cut.
TEST_CASE(AutoMix_ASessionLetsTheSoundHeldBackPlayOutBeforeTheSecondPlayerStops) {
    FakeDecks plain, held;
    held.heldBack = 1.3;
    MixSession plainSession(plain), heldSession(held);
    REQUIRE(plainSession.Start(Plan(), 200, 200).empty());
    REQUIRE(heldSession.Start(Plan(), 200, 200).empty());

    Run(plainSession, plain, 60);
    Run(heldSession, held, 60);

    CHECK(plainSession.GetStatus().phase == Phase::Done);
    CHECK(heldSession.GetStatus().phase == Phase::Done);
    CHECK_NEAR(held.stoppedAt - plain.stoppedAt, 1.3, 0.02);
    CHECK(held.ApplesAlone());
    CHECK(held.quiets == 0);  // far from the end of A: the second player plays on, as it always did
    CHECK(held.drops == 0);
}

// The second player stops a second after it reaches the end of A, and its stream with it: with 2.8 s held back and
// the mix ending 3.2 s before the end, it would stop before the end of A's fade is heard. Paused, it keeps its stream.
TEST_CASE(AutoMix_ASecondPlayerNearTheEndIsPausedWhileWhatIsHeldBackPlaysOut) {
    FakeDecks decks;
    decks.heldBack = 2.8;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 111.2, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.quiets == 1);
    CHECK(decks.drops == 0);
    CHECK_NEAR(decks.stoppedAt, 28 + 2.8, 0.05);  // A's last key at 108, then all that is held back
    CHECK(decks.ApplesAlone());
}

// A pause, a skip or a seek in the middle of a mix: the user moved on, so the 2.8 s Sing holds of the old song are not
// played out over the next one, and the second player goes at once.
TEST_CASE(AutoMix_AQuickCancelLetsGoOfWhatIsHeldBackAtOnce) {
    FakeDecks decks;
    decks.heldBack = 2.8;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 24);  // A at 104: mixing, Apple's player on B
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("skipped", true);
    Run(session, decks, 40);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.drops == 1);
    CHECK(decks.stops == 1);
    CHECK(decks.stoppedAt - 24 < 0.2);
    CHECK(decks.ApplesAlone());
}

// A slower failure fades the old song out as heard: what is held back of that fade plays out first.
TEST_CASE(AutoMix_ASlowFailureStillPlaysOutWhatIsHeldBack) {
    FakeDecks decks;
    decks.heldBack = 2.8;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 24);
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("cancelled");
    Run(session, decks, 40);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.drops == 0);
    CHECK(decks.stoppedAt - 24 > 2.8);
}

TEST_CASE(AutoMix_ASessionCarriesTheEndOfTheSongWhileApplesPlayerMovesOn) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Done);
    CHECK(status.reason.empty());
    CHECK(status.seeks == 1);  // one seek ahead is enough: the deck finds the samples, wherever it landed
    CHECK(status.leadSeconds >= LeadFor(Plan()));
    CHECK(std::abs(status.switchLagMs) <= 1.0);
    // Apple's player was told to leave A at the first key, for B at the plan's point and the time it takes to start
    CHECK(decks.armEnd == 100);
    CHECK_NEAR(decks.armAt, 30 + MixSession::kSwitchDelay, 1e-9);
    CHECK(decks.switched);
    CHECK(decks.stops == 1);
    CHECK(decks.disarms == 1);  // A, done, is let go; B plays on where the plan put it
    CHECK(decks.rewinds == 0);
    REQUIRE(!decks.gains.empty());
    CHECK(decks.ApplesAlone());
    CHECK(NoJump(decks.gains, 0.15));
    // halfway through the mix both songs play at the equal-power point
    bool sawMiddle = false;
    for (const DeckGains& set : decks.gains) {
        if (std::abs(set.main - set.tail) < 0.02 && set.main > 0.6 && set.main < 0.8) sawMiddle = true;
    }
    CHECK(sawMiddle);
}

// A Dolby Atmos song falls silent on Apple's player as soon as its end is set (16/12/2026): the deck's proven copy
// takes A over first, and the switch is armed only once Apple's A is no longer heard.
TEST_CASE(AutoMix_WhereArmingSilencesTheSongTheDeckCarriesItFirst) {
    FakeDecks decks;
    decks.silencesA = true;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    const Status status = session.GetStatus();
    CHECK(status.phase == Phase::Done);
    CHECK(status.reason.empty());
    CHECK(decks.mainAtArm == 0);
    CHECK(decks.armedClock + decks.aOrigin < SwitchTime(Plan()) - 1);  // armed long before the switch
    CHECK(decks.armEnd == 100);
    CHECK(decks.switched);
    CHECK(decks.ApplesAlone());
    CHECK(NoJump(decks.gains, 0.15));
}

TEST_CASE(AutoMix_ACutIsNotArmedWhereArmingSilencesTheSong) {
    FakeDecks decks;
    decks.silencesA = true;
    MixSession session(decks);
    REQUIRE(session.Start(CutPlan(), 110.3, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.armedClock < 0);
    CHECK(!decks.switched);
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_TheDeckTakesTheSongBeforeItsSpeedMoves) {
    FakeDecks decks;
    MixPlan plan = Plan();
    plan.rate = 1.05;
    plan.rateFrom = 92;
    plan.keys = {{100, 1, 0, 1, 0}, {104, 1, 1, 0.5, 0.5}, {108, 0, 1, 0, 1}};
    MixSession session(decks);
    REQUIRE(session.Start(plan, 200, 200).empty());
    Run(session, decks, 11.9);  // A at 91.9, just before its speed moves
    CHECK(session.GetStatus().phase == Phase::TakingOver);
    REQUIRE(!decks.gains.empty());
    CHECK(decks.gains.back().tail == 1);  // the deck's copy already carries A
    CHECK(decks.gains.back().main == 0);
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Done);
    // Apple's player, at normal speed, leaves A when the faster copy reaches the first key
    CHECK_NEAR(decks.armEnd, SwitchTime(plan), 1e-9);
    CHECK(decks.armEnd < 100);
    CHECK(std::abs(status.switchLagMs) <= 1.0);
    CHECK(status.leadSeconds >= LeadFor(plan));
    bool swapped = false;
    for (const DeckGains& set : decks.gains) {
        if (set.tailLow < 0.2 && set.mainLow > 0.8 && set.tail > 0) swapped = true;
    }
    CHECK(swapped);  // A's bass left before A did
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_TheNextSongsLateStartIsLearnedAndMadeUpFor) {
    FakeDecks decks;
    decks.bLate = 0.095;  // later than the 65 ms the session starts from
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK_NEAR(decks.armAt, 30 + MixSession::kSwitchDelay, 1e-9);
    CHECK_NEAR(session.GetStatus().switchLagMs, 30, 1.5);  // 95 ms late, 65 made up for
    // The next mix: B is sought the 95 ms learned further and comes in on its point.
    decks.Reset();
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, decks.t + 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK_NEAR(decks.armAt, 30.095, 0.0015);
    CHECK(std::abs(session.GetStatus().switchLagMs) <= 1.5);
}

TEST_CASE(AutoMix_ANextSongThatStartsWithSilenceOfItsOwnDoesNotMoveTheDelayMadeUpFor) {
    // Apple's player starts B 60 ms late at each switch; a next song that starts with 55 ms of silence of its own
    // looks 55 ms later still (20/11/2026). The mixes after it still make up for 60 ms and B comes in on its beat,
    // where an average of the delays seen had it 16 ms early.
    FakeDecks decks;
    MixSession session(decks);
    for (const double late : {0.060, 0.060, 0.060, 0.115, 0.060}) {
        decks.Reset();
        decks.bLate = late;
        REQUIRE(session.Start(Plan(), 200, 200).empty());
        Run(session, decks, decks.t + 60);
        REQUIRE(session.GetStatus().phase == Phase::Done);
    }
    CHECK_NEAR(decks.armAt, 30.060, 0.0015);
    CHECK(std::abs(session.GetStatus().switchLagMs) <= 1.5);
}

TEST_CASE(AutoMix_AMixCanEndWithTheSongOnItsLastHit) {
    // The second player plays A two seconds ahead of what is heard: through A, it would stop, and its stream with the
    // deck's sound in it. Paused a little before A's end, its stream goes on and the deck plays what it holds, so a
    // mix may end with A instead of 3 s before (20/11/2026: a song's last hit was never heard).
    FakeDecks decks;
    MixSession session(decks);
    const double aEnds = 108 + kGhostEndMargin + 0.01;
    REQUIRE(session.Start(Plan(), aEnds, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.quiets == 1);
    CHECK(decks.quietAt >= aEnds - kGhostEndMargin - 0.05 && decks.quietAt < aEnds - kGhostEndMargin + 0.05);
}

TEST_CASE(AutoMix_AMixOutOfDolbyAtmosIsOverBeforeTheSong) {
    // The second player's spatial stream ends with A, paused or slowed: 0.4 s before the end the mix failed with "the
    // second player stopped" (26/12/2026).
    FakeDecks decks;
    MixSession session(decks);
    const double room = SpatialEndRoom(Plan());
    decks.endsWithA = 108 + room - 0.01;
    CHECK(session.Start(Plan(), decks.endsWithA, 200) == "the mix ends too close to the end of a song in Dolby Atmos");
    decks.endsWithA = 108 + room + 0.01;
    REQUIRE(session.Start(Plan(), decks.endsWithA, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);

    MixPlan slowed = Plan();
    slowed.rate = 0.95;
    slowed.rateFrom = slowed.keys.front().at - 4;
    CHECK(SpatialEndRoom(slowed) > room + 0.3);  // heard later and later behind the second player
}

TEST_CASE(AutoMix_TheDeckHasTheNextKeyWhereItFallsBeforeTheThreadCouldStall) {
    // Inside Apple's player the mix's thread can stall for a fifth of a second (20/11/2026). During a mix the deck is
    // given the plan's gains for the next moments at each tick, the next key exactly where it falls: a key within a
    // stall lands on time.
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());  // A gone and B full at 108
    Run(session, decks, 27.9);                          // A at 107.9
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    bool found = false;
    for (const auto& [seconds, set] : decks.ahead) {
        if (std::abs(decks.aheadHeard + seconds - 108) < 1e-6) found = set.main == 1 && set.tail == 0;
    }
    CHECK(found);
    double last = 0;
    for (const auto& [seconds, set] : decks.ahead) last = std::max(last, seconds);
    CHECK(last >= 0.7);  // longer than a stall
}

TEST_CASE(AutoMix_TheDeckFiltersEachSongAsTheCrossoverSays) {
    // Apple's player is on B during the mix: B's high-pass is the deck's main stream's, A's low-pass its copy's.
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(CrossoverPlan(), 200, 200).empty());
    Run(session, decks, 23.9);  // A at 103.9
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    bool found = false;
    for (const auto& [seconds, set] : decks.ahead) {
        if (std::abs(decks.aheadHeard + seconds - 104) < 1e-6) {
            found = std::abs(set.mainThin - 0.3) < 1e-6 && std::abs(set.tailMuffle - 0.6) < 1e-6;
        }
    }
    CHECK(found);
}

TEST_CASE(AutoMix_ACancelledCrossoverOpensTheNextSongAgainWithoutAJump) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(CrossoverPlan(), 200, 200).empty());
    Run(session, decks, 24);  // A at 104: B through its high-pass, A muffled
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("cancelled");
    const size_t from = decks.gains.size();
    Run(session, decks, 30);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.ApplesAlone());
    REQUIRE(decks.gains.size() > from + 10);
    CHECK(decks.gains[from].mainThin > 0.2);  // B's high-pass opens over the recovery, not at once
    for (size_t i = from + 1; i < decks.gains.size(); i++) {
        CHECK(std::abs(decks.gains[i].mainThin - decks.gains[i - 1].mainThin) <= 0.05);
    }
}

TEST_CASE(AutoMix_ANextSongLateOnTheBeatSetsTheStretchedOldSongBack) {
    // A switch a few passes late (+30 ms on a beat mix, 20/11/2026) cannot be foreseen. Once B plays it is measured,
    // and A, stretched on the beat, is set back by as much; a mix at A's own speed is left alone.
    FakeDecks decks;
    decks.bLate = MixSession::kSwitchDelay + 0.03;
    MixPlan plan = Plan();
    plan.rate = 1.03;
    plan.rateFrom = 92;
    MixSession session(decks);
    REQUIRE(session.Start(plan, 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    REQUIRE(decks.nudges.size() == 1);
    CHECK_NEAR(decks.nudges.front(), 0.03, 1e-6);
    FakeDecks plain;
    plain.bLate = MixSession::kSwitchDelay + 0.03;
    MixSession plainSession(plain);
    REQUIRE(plainSession.Start(Plan(), 200, 200).empty());
    Run(plainSession, plain, 60);
    CHECK(plain.nudges.empty());
}

TEST_CASE(AutoMix_ASecondPlayerWhoseSoundEscapesTheDeckEndsTheMixAtOnce) {
    // The second player can move to a stream the deck cannot take (another rate, 20/11/2026): from then on what it
    // plays is not the deck's. Before the mix is heard it is called off at once; during it, A leaves as on a failure.
    for (const double at : {17.0, 22.0}) {  // ready, then mixing
        FakeDecks decks;
        MixSession session(decks);
        REQUIRE(session.Start(Plan(), 200, 200).empty());
        Run(session, decks, at);
        decks.captured = false;
        Run(session, decks, at + 0.05);
        CHECK(session.GetStatus().reason == "the second player's sound left the deck");
        Run(session, decks, 60);
        CHECK(decks.ApplesAlone());
    }
}

TEST_CASE(AutoMix_ApplesPlayerStuckAtTheSwitchIsWaitedFor) {
    // Apple's player can stall half a second right at the switch (0.52 s on 20/11/2026), A held at its end. The deck's
    // copy plays on meanwhile: what tells that Apple's player did not switch is Apple's own A going past its end.
    FakeDecks decks;
    decks.switchStall = 0.6;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(session.GetStatus().reason.empty());
}

TEST_CASE(AutoMix_TheSecondPlayerStartsOnlyShortlyBeforeTheMix) {
    FakeDecks decks;
    decks.aOrigin = 20;  // 80 s before the mix
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(!decks.ghostOn);
    CHECK(session.GetStatus().phase == Phase::Waiting);
    CHECK(session.TickInterval() >= 0.2);  // nothing to do yet: the thread may sleep
}

TEST_CASE(AutoMix_ACancelledMixFadesTheOldSongOut) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 24);  // A at 104: mixing, Apple's player on B
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("cancelled");
    Run(session, decks, 30);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "cancelled");
    CHECK(decks.rewinds == 0);  // B goes on, A's end is just faded out
    CHECK(decks.disarms == 1);  // and A, done, is let go
    CHECK(!decks.ghostOn);
    CHECK(decks.ApplesAlone());
    CHECK(NoJump(decks.gains, 0.15));
}

TEST_CASE(AutoMix_ACancelBeforeTheSwitchPutsEverythingBack) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 19.85);  // A at 99.85: the copies of A have crossed, Apple's player still on A
    REQUIRE(session.GetStatus().phase == Phase::TakingOver);
    session.Cancel("paused", true);
    Run(session, decks, 25);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.rewinds == 1);  // A plays to its own end, B from its start
    CHECK(!decks.switched);
    CHECK(!decks.ghostOn);
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_ASkipBeforeTheMixStartsTheNextSongFromItsBeginning) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);  // A at 97: ready, B sought to the plan's point
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.switched = true;  // the user skips: Apple's player goes to B, where the plan put it
    decks.switchClock = decks.t;
    session.Cancel("skipped", true);
    Run(session, decks, 20);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.rewinds == 1);
    std::optional<double> b = decks.MainTime();
    REQUIRE(b.has_value());
    CHECK(*b < 3.5);  // from its start, not from the plan's 30 s
    CHECK(!decks.ghostOn);
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_ADeckThatStarvesDuringTheMixGivesTheSoundBack) {
    FakeDecks decks;
    decks.freezeAt = 23;  // A at 103, in the middle of the mix
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 40);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player stopped");
    CHECK(!decks.ghostOn);
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_ADeckThatLosesItsPlaceAfterTheSwitchLetsTheNextSongPlayOn) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 24);  // A at 104: mixing, Apple's player on B
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    decks.aligned = false;  // the second player's stream broke: the deck no longer tells A's time
    Run(session, decks, 30);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player stopped");
    CHECK(decks.rewinds == 0);  // B switched on the plan: it plays on, not from its start again
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_AChangedQueueDropsThePlanBeforeAnythingIsHeard) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    decks.next = "C";
    Run(session, decks, 5);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(session.GetStatus().reason == "the queue changed");
    CHECK(!decks.ghostOn);
}

TEST_CASE(AutoMix_ASongTooQuietToRecogniseIsNotMixed) {
    FakeDecks decks;
    decks.silent = true;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player could not be put in step");
    CHECK(decks.aligns > 3);  // it kept looking while there was time
    CHECK(!decks.ghostOn);
    CHECK(!decks.armed);
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_ASecondPlayerNobodyCouldCaptureNeverSounds) {
    FakeDecks decks;
    decks.captured = false;  // its sound would go straight to the speakers
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player did not play");
    CHECK(status.seeks == 0);
    CHECK(!decks.ghostOn);
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_ASeekThatLandsShortIsDoneAgain) {
    FakeDecks decks;
    decks.latencies = {0.9, 0.9};  // the first seek lands almost a second behind: not enough lead
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Done);
    CHECK(status.seeks == 2);
    CHECK(status.leadSeconds >= LeadFor(Plan()));
}

TEST_CASE(AutoMix_ACopyThatDriftedBeforeTheMixIsNeverHeard) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.copyError = 0;  // the two copies no longer say the same thing...
    decks.silent = true;  // ...and the deck cannot find Apple's sound again
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player drifted");
    CHECK(status.cutOnPlan);
    CHECK(decks.kept == 1);
    CHECK(decks.rewinds == 0);
    CHECK(decks.NothingHeard());
}

// The deck's copy goes on air only once it was measured to be Apple's own sound. A search can land on the wrong
// beat, at another level (seen on 20/11/2026: 0.29 s off and 1.5 dB under, at a match of 0.81): only the measure
// that follows tells, and no measure is no proof.
TEST_CASE(AutoMix_ACopyNeverMeasuredIsNeverHeard) {
    FakeDecks decks;
    decks.copyError = NAN;  // found, but never compared: a passage too quiet, or a copy the deck could not read back
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player's copy could not be checked");
    CHECK(decks.NothingHeard());
}

// Apple's player is armed for the switch only once the deck has measured its copy to be Apple's own sound. A copy never
// proven calls the mix off with nothing armed: A plays to its own end and B from its start, as without AutoMix. Cutting
// on the plan's point instead could stop A in the middle of a chorus (issue #15, 07/12/2026).
TEST_CASE(AutoMix_ACopyNeverProvenLeavesApplesPlayerAsItPlays) {
    FakeDecks decks;
    decks.copyError = NAN;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player's copy could not be checked");
    CHECK(!status.cutOnPlan);
    CHECK(!decks.armed);
    CHECK(decks.kept == 0);
    CHECK(decks.disarms == 0);  // nothing to take back
    CHECK(decks.stops == 1);
    CHECK(decks.NothingHeard());
}

// A copy measured off before anything is armed (issue #15, 06/12/2026: -17.2 and -14.4 dB) is looked for again, then
// called off with Apple's player left as it plays.
TEST_CASE(AutoMix_ACopyMeasuredOffBeforeTheSwitchIsArmedLeavesApplesPlayerAsItPlays) {
    FakeDecks decks;
    decks.copyError = -14.4;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player drifted");
    CHECK_NEAR(status.copyErrorDb, -14.4, 1e-9);
    CHECK(!status.cutOnPlan);
    CHECK(!decks.armed);
    CHECK(decks.kept == 0);
    CHECK(decks.aligns > 1);  // it looked again while there was time
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_TheSwitchIsArmedOnlyOnceTheCopyIsMeasured) {
    FakeDecks decks;
    decks.measuredFrom = 16;  // the deck is in step well before, and has its first measure only then
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 15.9);
    CHECK(session.GetStatus().phase == Phase::Aligning);
    CHECK(!decks.armed);
    Run(session, decks, 16.5);
    CHECK(session.GetStatus().phase == Phase::Ready);
    CHECK(decks.armed);
    CHECK_NEAR(session.GetStatus().copyErrorDb, -60, 1e-9);
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
}

// Taking A's end back while A plays empties Apple's sound for a tenth of a second (issue #15, recorded 01/12/2026, 8 s
// before the switch as well as 0.3 s): a copy lost once the switch is armed leaves the switch armed, and Apple's player
// cuts to B on the plan's point. B from that point sounded like a skip into the song (issue #15, 02/12/2026): A fades
// out before the cut instead, decided early enough for the whole fade, and B starts from its start.
TEST_CASE(AutoMix_AMixCalledOffBeforeItIsHeardLeavesApplesPlayerToCutOnThePlan) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.copyError = NAN;  // proven when armed, then never measured again
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.cutOnPlan);
    CHECK(decks.kept == 1);
    CHECK(decks.disarms == 0);  // A's end is never taken back
    CHECK(decks.armed);
    CHECK(decks.stops == 1);    // the second player stops
    decks.t += 5;
    CHECK(decks.MainOnNext());  // and Apple's player goes to B on its own, at the plan's point
    CHECK(decks.armAt == 0);    // B from its start, not from the plan's point
    CHECK(decks.NothingHeard());
    const double cut = SwitchTime(Plan());
    CHECK_NEAR(decks.fadeTo, cut - kCallOffFadeEnd, 1e-9);
    CHECK_NEAR(decks.fadeTo - decks.fadeFrom, kCallOffFade, 1e-9);
    CHECK(decks.keptAt <= cut - MixSession::kCallOffLead + 0.02);  // in time for all of it
}

// The fade Apple's stream gets: whole until its start, gone at its end, back only if Apple's player never cut.
TEST_CASE(AutoMix_AMixCalledOffFadesTheSongOutBeforeTheCut) {
    CHECK(CallOffGain(0.5, 1, 2.5) == 1);
    CHECK_NEAR(CallOffGain(1.75, 1, 2.5), 0.5, 1e-9);
    CHECK(CallOffGain(2.5, 1, 2.5) == 0);
    CHECK(CallOffGain(2.5 + kCallOffHold - 0.01, 1, 2.5) == 0);
    CHECK(CallOffGain(2.5 + kCallOffHold, 1, 2.5) == 1);
}

// The user moving on is no failure of the copy: the switch is taken back as before.
TEST_CASE(AutoMix_AMixCalledOffByTheUserBeforeItIsHeardTakesTheSwitchBack) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    session.Cancel("the queue changed", true);
    Run(session, decks, decks.t + 1);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(!status.cutOnPlan);
    CHECK(decks.kept == 0);
    CHECK(decks.rewinds == 1);
}

// The second player can move to a new stream while the mix waits (a song that also has a Dolby Atmos version, issue
// #15): what the deck had found no longer holds and nothing is measured any more. It looks for Apple's sound again.
TEST_CASE(AutoMix_ACopyLostBeforeTheMixIsFoundAgain) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    const int aligns = decks.aligns;
    decks.aligned = false;  // a new stream of the second player: the deck's place in it is gone
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Done);
    CHECK(decks.aligns > aligns);
}

// The session reads the deck's measure four times a second: one that came in since its last look is read again when
// the mix is decided, rather than calling off a copy the deck has just checked.
TEST_CASE(AutoMix_ACopyMeasuredJustBeforeTheMixIsHeard) {
    FakeDecks decks;
    // A at 97.995: the deck's first measure comes a few ms before the mix is decided, kCallOffLead before the switch
    decks.measuredFrom = 17.995;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 30);
    CHECK(session.GetStatus().phase != Phase::Failed);
    CHECK(!decks.NothingHeard());
}

// A copy in step and at Apple's level measures -21.6 dB at worst under the deck's band (half a frame apart, bright
// music, 20/11/2026), and -38 to -120 dB on most mixes. One at -14.6 dB (issue #10, 29/11/2026) is not that copy:
// it is up to 1.5 dB off, or a frame or more out of step, and nothing it plays has been proven Apple's.
TEST_CASE(AutoMix_ACopyFurtherFromApplesThanTwoPlayersCanBeIsNeverHeard) {
    FakeDecks decks;
    decks.copyError = -14.6;
    decks.foundAgainError = -14.6;  // searched again, the deck finds the same copy
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player drifted");
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_ACopyHalfAFrameOffOnBrightMusicIsHeard) {
    FakeDecks decks;
    decks.copyError = -21.6;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(!decks.NothingHeard());
}

TEST_CASE(AutoMix_ACopyFoundAgainButNotMeasuredYetIsNeverHeard) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.copyError = 0;                         // the copy is not Apple's sound...
    decks.foundAgainLead = LeadFor(Plan()) + 0.5;  // ...each search finds another place that fits the lead...
    decks.foundAgainError = NAN;                 // ...which the deck has not measured yet when the mix is due
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(decks.aligns > 1);
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_ASecondPlayerTooFarAheadOfASlowedSongIsSentAgain) {
    FakeDecks decks;
    MixPlan plan = Plan();
    plan.rate = 0.92;  // the deck falls 1.3 s further behind the second player during the mix
    plan.rateFrom = 92;
    // What the deck holds covers the lead it starts with and what a slower A adds to it, not more.
    decks.foundAgainLead = LeadFor(plan) + 1.2;
    MixSession session(decks);
    REQUIRE(session.Start(plan, 200, 200).empty());
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player could not be put in step");
    CHECK(status.seeks > 1);
    CHECK(decks.NothingHeard());
    CHECK(HoldFor(plan) > HoldFor(Plan()) + 1.3);
}

TEST_CASE(AutoMix_ACopyFoundAgainTooCloseIsNeverHeard) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.copyError = 0;                            // the second player dropped sound...
    decks.foundAgainLead = LeadFor(Plan()) - 0.1;   // ...and is found again with less lead than the mix needs
    Run(session, decks, 60);
    Status status = session.GetStatus();
    CHECK(status.phase == Phase::Failed);
    CHECK(status.reason == "the second player drifted");
    CHECK(decks.NothingHeard());
}

// A ballad left to finish, or a song that ends on a hit: Apple's player alone goes from A's end to B's start. No
// second player plays, so A may go on up to its very end.
TEST_CASE(AutoMix_ACutNeedsNoSecondPlayerAndMayEndAtTheEndOfTheSong) {
    CHECK(Cuts(CutPlan()));
    CHECK(!Cuts(Plan()));
    CHECK(Check(CutPlan(), 110.3, 200).empty());  // no room is needed after a cut
    CHECK(!Check(CutPlan(), 110, 200).empty());   // but it is still within the song
    MixPlan plan = CutPlan();
    plan.rate = 1.04;
    plan.rateFrom = 100;
    CHECK(!Check(plan, 200, 200).empty());  // nothing plays A faster or slower
    plan = CutPlan();
    plan.keys = {{110, 1, 0}, {110, 0.5, 1}};
    CHECK(!Check(plan, 200, 200).empty());  // A is gone after it

    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(CutPlan(), 110.3, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.stops == 0);  // no second player was started
    CHECK(decks.aligns == 0);
    CHECK(decks.armEnd == 110);
    CHECK_NEAR(decks.armAt, 2 + MixSession::kSwitchDelay, 1e-9);
    CHECK(decks.switched);
    CHECK(decks.disarms == 1);  // A, done, is let go
    CHECK(decks.rewinds == 0);
    CHECK(decks.NothingHeard());
}

TEST_CASE(AutoMix_ASkipBeforeACutStartsTheNextSongFromItsBeginning) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(CutPlan(), 200, 200).empty());
    Run(session, decks, 28);  // A at 108: Apple's player armed
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    decks.switched = true;  // the user skips: Apple's player goes to B, where the plan put it
    decks.switchClock = decks.t;
    Run(session, decks, 30);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.rewinds == 1);
}

TEST_CASE(AutoMix_CheckKeepsTheEchoAndTheLoopWithinWhatCanBePlayed) {
    CHECK(Check(EchoPlan(), 200, 200).empty());
    MixPlan plan = EchoPlan();
    plan.echo.to = 109;
    CHECK(!Check(plan, 200, 200).empty());  // thrown after A is gone
    plan.echo = {99, 104, 0.5, 0.5};
    CHECK(!Check(plan, 200, 200).empty());  // before the deck carries A
    plan.echo = {106, 106, 0.5, 0.5};
    CHECK(!Check(plan, 200, 200).empty());
    plan.echo = {104, 106, 3, 0.5};
    CHECK(!Check(plan, 200, 200).empty());  // repeats too far apart
    plan.echo = {104, 106, -0.5, 0.5};
    CHECK(!Check(plan, 200, 200).empty());  // not a delay, not "no echo" either
    plan.echo = {104, 106, 0.5, 0.95};
    CHECK(!Check(plan, 200, 200).empty());  // repeats that would never end
    plan.echo = {104, 106, 0.5, 0.5, 0};
    CHECK(!Check(plan, 200, 200).empty());  // an echo no one hears
    plan.echo.level = kMaxEchoLevel + 0.5;
    CHECK(!Check(plan, 200, 200).empty());
    plan.echo.level = kMaxEchoLevel;
    CHECK(Check(plan, 200, 200).empty());
    plan = CutPlan();
    plan.echo = {110, 110, 0.5, 0.5};
    CHECK(!Check(plan, 200, 200).empty());  // a cut has no deck to echo A
    CHECK_NEAR(EchoAfter(EchoPlan()), 2, 1e-9);
    plan = EchoPlan();
    plan.echo.feedback = 0;
    CHECK(EchoAfter(plan) == 0);  // one repeat, heard before the last key
    plan.echo.feedback = 0.9;
    CHECK_NEAR(EchoAfter(plan), 8 - 2, 1e-9);  // 8 s at most
    plan = EchoPlan();
    plan.echo.level = 2 * kEchoLevel;
    CHECK_NEAR(EchoAfter(plan), 2.5, 1e-9);  // twice as loud: a repeat more to get as far down
    CHECK(EchoAfter(Plan()) == 0);

    // A loop needs the second player only until the deck holds it: the mix may outlast A.
    CHECK(Check(LoopPlan(), 106, 200).empty());
    CHECK(!Check(Plan(), 106, 200).empty());
    plan = LoopPlan();
    plan.loop.from = 104;
    CHECK(!Check(plan, 106, 200).empty());  // A must go on a second after the loop, or the second player stops first
    plan.loop = {99, 2};
    CHECK(!Check(plan, 200, 200).empty());  // before the mix
    plan.loop = {102, 0.1};
    CHECK(!Check(plan, 200, 200).empty());
    plan.loop = {102, 9};
    CHECK(!Check(plan, 200, 200).empty());
    plan = LoopPlan();
    CHECK(!Check(plan, 102.5, 200).empty());  // the mix itself starts too close to the end
    plan = CutPlan();
    plan.loop = {110, 2};
    CHECK(!Check(plan, 200, 200).empty());
}

TEST_CASE(AutoMix_AnEchoTakesAOnlyWhileThrownAndRingsOutAfterTheMix) {
    FakeDecks plain, echoed;
    MixSession plainSession(plain), echoSession(echoed);
    REQUIRE(plainSession.Start(Plan(), 200, 200).empty());
    REQUIRE(echoSession.Start(EchoPlan(), 200, 200).empty());
    Run(plainSession, plain, 60);
    Run(echoSession, echoed, 60);
    CHECK(echoSession.GetStatus().phase == Phase::Done);
    CHECK_NEAR(echoed.stoppedAt - plain.stoppedAt, 2, 0.02);  // the deck goes once the repeats are over
    for (const DeckGains& set : plain.gains) CHECK(set.echoSend == 0 && set.echoReturn == 0);
    bool thrown = false;
    double lastReturn = 1;
    for (size_t i = 0; i < echoed.gains.size(); i++) {
        const DeckGains& set = echoed.gains[i];
        const double a = 80 + echoed.gainClock[i];  // A's time, as the deck carries it
        if (a > 104.05 && a < 105.95) thrown = thrown || set.echoSend == 1;
        if (a < 103.95 || a > 106.05) CHECK(set.echoSend == 0);
        if (a > 101 && a < 109) CHECK(set.echoReturn == 1);  // heard all along, and a second after the last key
        if (a > 109.05 && a < 110 && set.echoReturn > 0) {
            CHECK(set.echoReturn < 1);  // then faded out over the last second of the repeats
            CHECK(set.echoReturn <= lastReturn);
            lastReturn = set.echoReturn;
        }
    }
    CHECK(thrown);
    CHECK(lastReturn < 0.05);
    CHECK(echoed.ApplesAlone() && echoed.gains.back().echoReturn == 0);
}

TEST_CASE(AutoMix_AFailedMixFadesItsEchoOutWithA) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(EchoPlan(), 200, 200).empty());
    Run(session, decks, 25);  // A at 105: thrown
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("the queue changed");
    const double from = decks.t;
    Run(session, decks, 40);
    CHECK(session.GetStatus().phase == Phase::Failed);
    CHECK(decks.stoppedAt - from < MixSession::kRecoverSeconds + 0.05);  // no waiting for the repeats
    CHECK(decks.ApplesAlone() && decks.gains.back().echoReturn == 0);
}

TEST_CASE(AutoMix_TheDeckStaysForTheWayOutOfTheNextSongsEffects) {
    MixPlan remixed = Plan();
    remixed.remix.emplace().tempo = 120;
    remixed.remix->next.filters.push_back({remixed.keys.front().at, true, {{remixed.keys.front().at, 20}}, {}});
    FakeDecks plain, effects, failing;
    MixSession plainSession(plain), effectsSession(effects), failingSession(failing);
    REQUIRE(plainSession.Start(Plan(), 200, 200).empty());
    REQUIRE(effectsSession.Start(remixed, 200, 200).empty());
    REQUIRE(failingSession.Start(remixed, 200, 200).empty());
    Run(plainSession, plain, 60);
    Run(effectsSession, effects, 60);
    CHECK(effectsSession.GetStatus().phase == Phase::Done);
    CHECK_NEAR(effects.stoppedAt - plain.stoppedAt, 0.1, 0.02);
    CHECK(effects.remixesEnded == 0);
    Run(failingSession, failing, 25);
    REQUIRE(failingSession.GetStatus().phase == Phase::Mixing);
    failingSession.Cancel("the queue changed");
    Run(failingSession, failing, 40);
    CHECK(failing.remixesEnded == 1);
}

TEST_CASE(AutoMix_ALoopSlowsTheSecondPlayerOnceHeldAndMayOutlastTheSong) {
    FakeDecks decks;
    decks.loopHeld = true;  // the deck holds the loop early: nothing changes until its copy is heard
    MixSession session(decks);
    REQUIRE(session.Start(LoopPlan(), 106, 200).empty());
    Run(session, decks, 19.5);  // A at 99.5: ready, the second player still needed to keep the copies in step
    REQUIRE(session.GetStatus().phase == Phase::Ready);
    CHECK(decks.slows == 0);
    Run(session, decks, 20.5);
    CHECK(decks.slows == 1);
    CHECK(decks.quiets == 0);  // a paused player's stream stops 5 s later, and the loop with it
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.slows == 1);
    CHECK(decks.quiets == 0);
    CHECK_NEAR(decks.stoppedAt, 32, 0.05);  // the last key at 112: A's time runs on through the loop
    CHECK(decks.ApplesAlone());
}

TEST_CASE(AutoMix_ALoopNotHeldLeavesTheSecondPlayerPlaying) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(LoopPlan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.quiets == 0 && decks.slows == 0);
}

// The interface shows the mix as long before Apple's switch as it is heard after it: while Apple's player is still on
// A, the session tells how long until the switch, and from the start how long the mix is heard after it.
TEST_CASE(AutoMix_ASessionTellsHowLongUntilTheSwitchAndHowLongTheMixIsHeardAfter) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(EchoPlan(), 200, 200).empty());
    CHECK_NEAR(session.GetStatus().heardFor, 8 + 2, 1e-9);  // the keys, then the echo's repeats
    Run(session, decks, 15);
    REQUIRE(session.GetStatus().phase != Phase::Failed);
    CHECK_NEAR(session.GetStatus().switchIn, 100 - (80 + 15), 0.05);
    Run(session, decks, 19.5);
    CHECK_NEAR(session.GetStatus().switchIn, 0.5, 0.05);
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
}

TEST_CASE(AutoMix_TheMixShowsAsLongBeforeTheSwitchAsAfterIt) {
    Status status;
    status.heardFor = 4;
    status.switchIn = 4.5;
    for (Phase phase : {Phase::Preparing, Phase::Aligning, Phase::Ready, Phase::TakingOver}) {
        status.phase = phase;
        CHECK(!MixShown(status, false));
    }
    status.switchIn = 3.9;
    for (Phase phase : {Phase::Preparing, Phase::Aligning, Phase::Ready, Phase::TakingOver}) {
        status.phase = phase;
        CHECK(MixShown(status, false));
    }
    status.phase = Phase::Waiting;  // the second player not even started: nothing is sure to be mixed
    CHECK(!MixShown(status, false));
    status.heardFor = 30;  // a long mix: the old song's line shows it only so long
    status.phase = Phase::Ready;
    status.switchIn = kMixShownAhead + 0.1;
    CHECK(!MixShown(status, false));
    status.switchIn = kMixShownAhead - 0.1;
    CHECK(MixShown(status, false));
    status.switchIn = NAN;
    CHECK(!MixShown(status, false));
    status.heardFor = 0;  // a cut: Apple's player alone, nothing heard of a mix
    status.switchIn = -0.05;
    CHECK(!MixShown(status, false));
    status.phase = Phase::Mixing;
    CHECK(MixShown(status, true));
    status.phase = Phase::Recovering;
    CHECK(MixShown(status, true));    // the mix was heard: shown until the song is Apple's alone again
    CHECK(!MixShown(status, false));  // given up before the switch: it never was
    for (Phase phase : {Phase::Idle, Phase::Done, Phase::Failed}) {
        status.phase = phase;
        CHECK(!MixShown(status, true));
    }
}

TEST_CASE(AutoMix_ANewPlanReplacesOneWhoseMixHasNotBegun) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(Plan(), 200, 200).empty());
    Run(session, decks, 15);  // second player started, aligning or ready
    CHECK(decks.ghostOn);
    MixPlan later = Plan();
    later.keys = {{120, 1, 0}, {128, 0, 1}};
    CHECK(session.Start(later, 200, 200).empty());
    CHECK(!decks.ghostOn);
    CHECK(session.GetStatus().phase == Phase::Waiting);
}

TEST_CASE(AutoMix_ThePlanReadsAGateAndARolledLoop) {
    std::string error;
    std::optional<ampify::Json> json = ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],
        "gate":{"beats":[101,101.5,102],"on":0.25,"duck":0.3,"until":104},
        "loop":{"from":102,"length":2,"rolls":[[104,1],[105,0.5]]}})");
    REQUIRE(json.has_value());
    std::optional<MixPlan> plan = PlanFromJson(*json, &error);
    REQUIRE(plan.has_value());
    CHECK(Gates(*plan));
    CHECK(plan->gate.beats.size() == 3 && plan->gate.beats[1] == 101.5);
    CHECK(plan->gate.on == 0.25 && plan->gate.duck == 0.3 && plan->gate.until == 104);
    REQUIRE(plan->loop.rolls.size() == 2);
    CHECK(plan->loop.rolls[0].at == 104 && plan->loop.rolls[0].length == 1);
    CHECK(plan->loop.rolls[1].at == 105 && plan->loop.rolls[1].length == 0.5);
    plan = PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]]})"), &error);
    REQUIRE(plan.has_value());
    CHECK(!Gates(*plan) && plan->loop.rolls.empty());
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],
        "gate":{"beats":[101,"x"],"on":0.25,"duck":0.3,"until":104}})"), &error));
    CHECK(error.find("gate") != std::string::npos);
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],
        "gate":{"beats":[101],"on":0.25,"until":104}})"), &error));
    CHECK(!PlanFromJson(*ampify::Json::Parse(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],
        "loop":{"from":102,"length":2,"rolls":[[104]]}})"), &error));
    CHECK(error.find("rolls") != std::string::npos);
}

TEST_CASE(AutoMix_CheckKeepsTheGateAndTheRollsWithinWhatCanBePlayed) {
    CHECK(Check(GatePlan(), 200, 200).empty());
    MixPlan plan = GatePlan();
    plan.gate.beats = {101.5, 101};
    CHECK(!Check(plan, 200, 200).empty());  // out of order
    plan.gate.beats = {99.5, 101};
    CHECK(!Check(plan, 200, 200).empty());  // before the mix
    plan.gate.beats = {101, 108};
    CHECK(!Check(plan, 200, 200).empty());  // once A is gone
    plan = GatePlan();
    plan.gate.on = 0.01;
    CHECK(!Check(plan, 200, 200).empty());
    plan.gate.on = 2.5;
    CHECK(!Check(plan, 200, 200).empty());
    plan.gate.on = 0.48;
    CHECK(Check(plan, 200, 200).empty());   // over before the next beat's stab rises
    plan.gate.on = 0.5;
    CHECK(!Check(plan, 200, 200).empty());  // still falling as the next one rises
    plan = GatePlan();
    plan.gate.duck = 1.5;
    CHECK(!Check(plan, 200, 200).empty());
    plan = GatePlan();
    plan.gate.until = 101;
    CHECK(!Check(plan, 200, 200).empty());  // over before its first stab
    plan.gate.until = 109;
    CHECK(!Check(plan, 200, 200).empty());  // past the mix
    plan = GatePlan();
    plan.gate.beats.clear();
    for (size_t i = 0; i <= kMaxGateBeats; i++) plan.gate.beats.push_back(101 + 0.02 * static_cast<double>(i));
    CHECK(!Check(plan, 200, 200).empty());
    plan = CutPlan();
    plan.gate = {{110}, 0.25, 0, 110};
    CHECK(!Check(plan, 200, 200).empty());  // a cut has no deck to gate B

    CHECK(Check(RollPlan(), 106, 200).empty());
    plan = RollPlan();
    plan.loop.rolls = {{105, 1}};
    CHECK(!Check(plan, 200, 200).empty());  // not on a turn of the bar: the turns are at 104, 106...
    plan.loop.rolls = {{104, 2}};
    CHECK(!Check(plan, 200, 200).empty());  // not shorter
    plan.loop.rolls = {{104, 1}, {104.5, 0.5}};
    CHECK(!Check(plan, 200, 200).empty());  // not on a turn of the roll before
    plan.loop.rolls = {{104, 1}, {106, 0.5}, {105, 0.25}};
    CHECK(!Check(plan, 200, 200).empty());  // out of order
    plan.loop.rolls = {{104, 0.01}};
    CHECK(!Check(plan, 200, 200).empty());
    plan.loop.rolls = {{112, 1}};
    CHECK(!Check(plan, 200, 200).empty());  // after the mix
    plan = Plan();
    plan.loop.rolls = {{104, 1}};
    CHECK(!Check(plan, 200, 200).empty());  // nothing to roll
}

TEST_CASE(AutoMix_TheOutgoingVoiceGoesDownSmoothlyThenStaysDown) {
    const VoiceOut voice{100, 104, 0.3};
    CHECK(VoiceOutAt(voice, 90) == 1);
    CHECK(VoiceOutAt(voice, 100) == 1);
    CHECK_NEAR(VoiceOutAt(voice, 102), 0.65, 1e-12);  // half way down at half time
    CHECK_NEAR(VoiceOutAt(voice, 104), 0.3, 1e-12);
    CHECK_NEAR(VoiceOutAt(voice, 107), 0.3, 1e-12);
    // No corner where it starts or stops: its first and last tenth move far less than its middle tenth.
    const double middle = VoiceOutAt(voice, 101.8) - VoiceOutAt(voice, 102.2);
    CHECK(1 - VoiceOutAt(voice, 100.4) < 0.25 * middle);
    CHECK(VoiceOutAt(voice, 103.6) - 0.3 < 0.25 * middle);
    double before = 1;
    for (double at = 99; at <= 105; at += 0.05) {
        CHECK(VoiceOutAt(voice, at) <= before);
        before = VoiceOutAt(voice, at);
    }
    CHECK(!VoicesOut(Plan()));
    CHECK(VoiceOutAt(VoiceOut{}, 50) == 1);
}

TEST_CASE(AutoMix_CheckKeepsTheVoiceOutWithinTheMix) {
    MixPlan plan = Plan();
    plan.voiceOut = {100, 102.7, 0.3};
    CHECK(VoicesOut(plan));
    CHECK(Check(plan, 200, 200).empty());
    plan.voiceOut = {99, 102, 0.3};
    CHECK(!Check(plan, 200, 200).empty());  // before the mix
    plan.voiceOut = {104, 109, 0.3};
    CHECK(!Check(plan, 200, 200).empty());  // past it
    plan.voiceOut = {103, 101, 0.3};
    CHECK(!Check(plan, 200, 200).empty());  // backwards
    plan.voiceOut = {100, 102, 1.5};
    CHECK(!Check(plan, 200, 200).empty());
    plan.voiceOut = {100, 102, -0.1};
    CHECK(!Check(plan, 200, 200).empty());
    plan = CutPlan();
    plan.voiceOut = {110, 111, 0.3};
    CHECK(!Check(plan, 200, 200).empty());  // a cut has no fade to sing over
}

TEST_CASE(AutoMix_ThePlanReadsAVoiceOut) {
    std::string error;
    std::optional<MixPlan> plan = PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"voiceOut":{"from":100,"to":102.5,"keep":0.3}})"),
        &error);
    REQUIRE(plan.has_value());
    CHECK(VoicesOut(*plan));
    CHECK(plan->voiceOut.from == 100 && plan->voiceOut.to == 102.5 && plan->voiceOut.keep == 0.3);
    CHECK(!PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"voiceOut":{"from":100,"to":"x","keep":0.3}})"),
        &error));
    CHECK(error.find("voiceOut") != std::string::npos);
}

TEST_CASE(AutoMix_CheckKeepsTheReverbWithinTheMix) {
    MixPlan plan = Plan();
    plan.reverb = {100, 102, 0.75};
    CHECK(Reverbs(plan));
    CHECK(Check(plan, 200, 200).empty());
    CHECK(ReverbSendAt(plan, 99) == 0);
    CHECK_NEAR(ReverbSendAt(plan, 101), 0.375, 1e-9);
    CHECK(ReverbSendAt(plan, 107) == 0.75);  // until A is gone
    CHECK(ReverbSendAt(Plan(), 101) == 0);
    plan.reverb = {99, 102, 0.75};
    CHECK(!Check(plan, 200, 200).empty());  // before the mix
    plan.reverb = {104, 109, 0.75};
    CHECK(!Check(plan, 200, 200).empty());  // past it
    plan.reverb = {102, 102, 0.75};
    CHECK(!Check(plan, 200, 200).empty());  // at once
    plan.reverb = {100, 102, 1.5};
    CHECK(!Check(plan, 200, 200).empty());
    plan.reverb = {100, 102, NAN};
    CHECK(!Check(plan, 200, 200).empty());
    plan = CutPlan();
    plan.reverb = {110, 111, 0.75};
    CHECK(!Check(plan, 200, 200).empty());
}

TEST_CASE(AutoMix_ThePlanReadsAReverb) {
    std::string error;
    std::optional<MixPlan> plan = PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"reverb":{"from":100,"to":102,"send":0.75}})"),
        &error);
    REQUIRE(plan.has_value());
    CHECK(plan->reverb.from == 100 && plan->reverb.to == 102 && plan->reverb.send == 0.75);
    CHECK(!PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"reverb":{"from":100,"to":102}})"), &error));
    CHECK(error.find("reverb") != std::string::npos);
}

TEST_CASE(AutoMix_TheReverbIsFedFromThePlansTimeUntilAIsGone) {
    FakeDecks decks;
    MixSession session(decks);
    MixPlan plan = Plan();
    plan.reverb = {100, 102, 0.75};
    REQUIRE(session.Start(plan, 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    bool full = false;
    for (size_t i = 0; i < decks.gains.size(); i++) {
        const double a = 80 + decks.gainClock[i];
        if (a < 99.9) CHECK(decks.gains[i].reverbSend == 0);
        if (a > 100.5 && a < 101.5) CHECK_NEAR(decks.gains[i].reverbSend, (a - 100) / 2 * 0.75, 0.02);
        if (a > 102.1 && a < 107.9) {
            CHECK(decks.gains[i].reverbSend == 0.75);
            full = true;
        }
    }
    CHECK(full);
    CHECK(decks.ApplesAlone() && decks.gains.back().reverbSend == 0);
}

TEST_CASE(AutoMix_TheGateIsOnFromItsFirstStabToItsEnd) {
    const MixPlan plan = GatePlan();
    CHECK(GateAt(plan, 100.5) == 0);
    CHECK(GateAt(plan, 101 - kStabRise) == 1);
    CHECK(GateAt(plan, 103.99) == 1);
    CHECK(GateAt(plan, 104) == 0);  // the drop: B whole
    CHECK(GateAt(Plan(), 102) == 0);
    const Gate& gate = plan.gate;
    CHECK(StabAt(gate, 101 - 2 * kStabRise) == 0);
    CHECK_NEAR(StabAt(gate, 101 - kStabRise / 2), 0.5, 1e-9);
    CHECK(StabAt(gate, 101) == 1);  // the beat's first sample is whole
    CHECK(StabAt(gate, 101.24) == 1);
    CHECK_NEAR(StabAt(gate, 101.25 + kStabFall / 2), 0.5, 1e-9);
    CHECK(StabAt(gate, 101.25 + kStabFall) < 1e-9);
    CHECK(StabAt(gate, 101.4) == 0);
    CHECK(StabAt(gate, 103.6) == 1);  // the last stab
    CHECK(StabAt(gate, 100) == 0);
}

TEST_CASE(AutoMix_TheDeckGatesBFromTheFirstStabToTheDrop) {
    FakeDecks plain, gated;
    MixSession plainSession(plain), gateSession(gated);
    REQUIRE(plainSession.Start(Plan(), 200, 200).empty());
    REQUIRE(gateSession.Start(GatePlan(), 200, 200).empty());
    Run(plainSession, plain, 60);
    Run(gateSession, gated, 60);
    CHECK(gateSession.GetStatus().phase == Phase::Done);
    for (const DeckGains& set : plain.gains) CHECK(set.gate == 0);
    bool on = false;
    for (size_t i = 0; i < gated.gains.size(); i++) {
        const double a = 80 + gated.gainClock[i];  // A's time, as the deck carries it
        if (a > 101.05 && a < 103.95) on = on || gated.gains[i].gate == 1;
        if (a < 100.95 || a > 104.05) CHECK(gated.gains[i].gate == 0);
    }
    CHECK(on);
    CHECK(gated.ApplesAlone() && gated.gains.back().gate == 0);
}

// The gains given ahead hold the gate up to a millisecond before the drop: B is not let in over the step before it.
TEST_CASE(AutoMix_TheGateEndsOnTheDropItself) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(GatePlan(), 200, 200).empty());
    Run(session, decks, 23.5);  // A at 103.5: the drop in the gains given ahead
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    bool before = false, after = false;
    for (const auto& [seconds, set] : decks.ahead) {
        const double a = decks.aheadHeard + seconds;
        if (a < 104 - 0.0005 && a > 104 - 0.0015) before = set.gate == 1;
        if (std::abs(a - 104) < 0.0005) after = set.gate == 0;
    }
    CHECK(before);
    CHECK(after);
}

TEST_CASE(AutoMix_AFailedMixLetsBOutOfItsStabs) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(GatePlan(), 200, 200).empty());
    Run(session, decks, 22);  // A at 102: B in stabs
    REQUIRE(session.GetStatus().phase == Phase::Mixing);
    session.Cancel("paused");
    Run(session, decks, 30);
    CHECK(decks.ApplesAlone());
    CHECK(decks.gains.back().gate == 0);
}

namespace {

// As Apple's AutoMix writes one: both songs to one tempo over the whole mix, each opened or closed by its filters.
MixPlan GlidePlan() {
    MixPlan plan = Plan();
    plan.keys = {{100, 1, 0}, {110, 0, 1}};
    plan.rate = 0.9125;
    plan.glideTo = 110;
    plan.curves.a = {{109, 1, 1}, {110, 0, 1}};
    plan.curves.b = {{100, 0, 1}, {100.5, 1, 1}};
    plan.curves.aLowPass = {{100, 20000, -2}, {110, 200, 1}};
    plan.curves.bHighPass = {{100, 20000, -2}, {110, 10, 1}};
    plan.curves.bLowPass = {{100, 1200, 4}, {110, 20000, 1}};
    return plan;
}

}  // namespace

// Apple's plan of 10.43 s of a song at 0.9125 of its tempo in the end lasts 10.914745 s, and 11.43 s of the next.
TEST_CASE(AutoMix_AGlideLastsAsLongAsApplesAndKeepsTheSongsTogether) {
    MixPlan plan;
    plan.keys = {{115.1, 1, 0}, {125.53, 0, 1}};
    plan.bStart = 1.93;
    plan.rate = 10.43 / 11.43;
    plan.glideTo = 125.53;
    CHECK_NEAR(SecondsBetween(plan, 115.1, 125.53), 10.914745, 1e-5);
    CHECK_NEAR(NextTimeAt(plan, 125.53), 13.36, 1e-9);
    CHECK_NEAR(TimeAfter(plan, 115.1, 10.914745), 125.53, 1e-5);
    CHECK_NEAR(TimeAfter(plan, 118, SecondsBetween(plan, 118, 123)), 123, 1e-9);
    const Pace pace = NextPace(plan);
    CHECK_NEAR(pace.from, 11.43 / 10.43, 1e-9);
    CHECK_NEAR(pace.seconds, 11.43, 1e-9);
    for (double a = 115.1; a < 125.6; a += 1) {  // one tempo at every moment, and B's own at the end
        CHECK_NEAR(SpeedAt(plan, a) / pace.At(NextTimeAt(plan, a) - plan.bStart), plan.rate, 1e-9);
    }
    CHECK(pace.At(20) == 1);
    CHECK(SwitchTime(plan) == 115.1);
    plan.glideTo = 120;  // there before the end: A's speed stays at B's tempo
    CHECK_NEAR(SecondsBetween(plan, 120, 125), 5 / plan.rate, 1e-9);
    CHECK_NEAR(TimeAfter(plan, 116, SecondsBetween(plan, 116, 124)), 124, 1e-9);
}

// A cut opens no deck: the speed of the glide before it, kept by the platform, played the next song a third too fast.
TEST_CASE(AutoMix_ACutAfterAGlideBringsTheNextSongInAtItsOwnSpeed) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(GlidePlan(), 200, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK_NEAR(decks.armPace.from, 1 / 0.9125, 1e-9);
    CHECK_NEAR(decks.armPace.seconds, 10 / 0.9125, 1e-9);
    CHECK(decks.settles == 0);
    decks.t = 0;
    decks.switched = decks.armed = false;
    REQUIRE(session.Start(CutPlan(), 110.3, 200).empty());
    Run(session, decks, 60);
    CHECK(session.GetStatus().phase == Phase::Done);
    CHECK(decks.armPace.seconds == 0);
}

// Apple's player opens B's stream as it leaves A, a moment before its queue says so.
TEST_CASE(AutoMix_AGlideCalledOffOnceArmedIsSettled) {
    FakeDecks decks;
    MixSession session(decks);
    REQUIRE(session.Start(GlidePlan(), 200, 200).empty());
    Run(session, decks, 17);
    REQUIRE(decks.armed && !decks.MainOnNext());
    session.Cancel("moved in the song", true);
    Run(session, decks, 20);
    CHECK(!decks.armed);
    CHECK(decks.settles == 1);
}

// The shapes were read from Apple's own Automation.value(at:).
TEST_CASE(AutoMix_ACurveMovesAsApplesDo) {
    const Curve closing{{0, 20000, -2}, {10, 200, 1}}, opening{{0, 0, 4}, {10, 1, 1}}, in{{2, 0, 0.5}, {4, 1, 1}},
        out{{0, 1, -0.5}, {10, 0, 1}};
    CHECK_NEAR(CurveAt(closing, 1, 0), 20000 - 19800 * 0.19, 1e-6);
    CHECK_NEAR(CurveAt(closing, 5, 0), 20000 - 19800 * 0.75, 1e-6);
    CHECK_NEAR(CurveAt(opening, 7, 0), 0.2401, 1e-9);
    CHECK_NEAR(CurveAt(in, 3, 0), 0.70711, 1e-5);
    CHECK_NEAR(CurveAt(out, 1, 0), 1 - 0.05132, 1e-5);
    CHECK(CurveAt(in, 0, 0.3) == 0 && CurveAt(in, 9, 0.3) == 1);
    CHECK(CurveAt({}, 5, 0.3) == 0.3);
}

TEST_CASE(AutoMix_CheckKeepsAGlideAndItsCurvesWithinWhatCanBePlayed) {
    CHECK(Check(GlidePlan(), 200, 200).empty());
    auto refused = [](auto change) {
        MixPlan plan = GlidePlan();
        change(plan);
        return !Check(plan, 200, 200).empty();
    };
    CHECK(!refused([](MixPlan& p) { p.rate = 0.75; }));  // further than A could go alone
    CHECK(refused([](MixPlan& p) { p.rate = 0.65; }));
    CHECK(refused([](MixPlan& p) { p.rate = 1.5; }));
    CHECK(refused([](MixPlan& p) { p.rate = 0.75, p.glideTo = 0; }));
    CHECK(refused([](MixPlan& p) { p.glideTo = 100; }));
    CHECK(refused([](MixPlan& p) { p.glideTo = 111; }));
    CHECK(refused([](MixPlan& p) { p.glideTo = NAN; }));
    CHECK(refused([](MixPlan& p) { p.loop = {105, 2, {}}; }));
    CHECK(refused([](MixPlan& p) { p.curves.a.back().value = 0.2; }));
    CHECK(refused([](MixPlan& p) { p.curves.b.back().value = 0.8; }));
    CHECK(refused([](MixPlan& p) { p.curves.bLowPass.back().value = 5000; }));
    CHECK(refused([](MixPlan& p) { p.curves.bHighPass.back().value = 100; }));
    CHECK(refused([](MixPlan& p) { p.curves.aLowPass.front().value = 5; }));
    CHECK(refused([](MixPlan& p) { p.curves.aLowPass.front().at = 99; }));
    CHECK(refused([](MixPlan& p) { p.curves.aLowPass.front().power = 0; }));
    CHECK(refused([](MixPlan& p) { p.curves.a = {{105, 1, 1}, {105, 0, 1}}; }));
    CHECK(refused([](MixPlan& p) { p.curves.a = Curve(kMaxCurvePoints + 1); }));
}

TEST_CASE(AutoMix_AnEchoCanGrowAndFadeWithinTheMix) {
    std::string error;
    auto read = [&](const char* echo) {
        return PlanFromJson(*ampify::Json::Parse(std::string(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"echo":)") +
                                                 echo + "}"), &error);
    };
    const std::optional<MixPlan> plan =
        read(R"({"from":100,"to":104,"delay":0.5,"feedback":0.6,"level":0.5,"rises":true,"lowPass":3500,"fade":[106,108]})");
    REQUIRE(plan.has_value());
    CHECK(Check(*plan, 200, 200).empty());
    CHECK(plan->echo.lowPass == 3500);
    CHECK_NEAR(EchoSendAt(*plan, 101), 0.25, 1e-9);
    CHECK_NEAR(EchoSendAt(*plan, 103.99), 0.9975, 1e-9);
    CHECK(EchoSendAt(*plan, 104) == 0 && EchoSendAt(*plan, 99) == 0);
    CHECK(EchoReturnAt(*plan, 105) == 1 && EchoReturnAt(*plan, 108) == 0);
    CHECK_NEAR(EchoReturnAt(*plan, 107), 0.5, 1e-9);
    CHECK(EchoAfter(*plan) == 0);  // gone with the mix

    const std::optional<MixPlan> late = read(R"({"from":100,"to":104,"delay":0.5,"feedback":0.35,"level":1,"grow":[103,105],"fade":[106,108]})");
    REQUIRE(late.has_value());
    CHECK(Check(*late, 200, 200).empty());
    CHECK(EchoSendAt(*late, 101) == 1 && EchoReturnAt(*late, 102) == 0 && EchoReturnAt(*late, 105.5) == 1);
    CHECK_NEAR(EchoReturnAt(*late, 104), 0.5, 1e-9);
    CHECK_NEAR(EchoReturnAt(*late, 107), 0.5, 1e-9);

    const std::optional<MixPlan> usual = read(R"({"from":100,"to":104,"delay":0.5,"feedback":0.6})");
    REQUIRE(usual.has_value());
    CHECK(EchoSendAt(*usual, 100) == 1 && EchoReturnAt(*usual, 108) == 1 && usual->echo.lowPass == 0);

    auto refused = [&](auto change) {
        MixPlan other = *plan;
        change(other.echo);
        return !Check(other, 200, 200).empty();
    };
    CHECK(refused([](Echo& e) { e.lowPass = 5; }));
    CHECK(refused([](Echo& e) { e.fadeTo = 109; }));
    CHECK(refused([](Echo& e) { e.growFrom = 103, e.growTo = 109; }));
    CHECK(refused([](Echo& e) { e.growFrom = 103, e.growTo = 102; }));
    CHECK(refused([](Echo& e) { e.fadeFrom = 108; }));
    CHECK(refused([](Echo& e) { e.fadeFrom = 99; }));
    CHECK(!read(R"({"from":100,"to":104,"delay":0.5,"feedback":0.6,"fade":[106]})").has_value());
    CHECK(!read(R"({"from":100,"to":104,"delay":0.5,"feedback":0.6,"lowPass":"low"})").has_value());
}

TEST_CASE(AutoMix_ThePlanReadsAGlideAndItsCurves) {
    std::string error;
    std::optional<MixPlan> plan = PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"rate":0.8,"glideTo":108,)"
        R"("curves":{"volume":[[107,1],[108,0]],"nextLowPass":[[100,1200,4],[108,20000]]}})"), &error);
    REQUIRE(plan.has_value());
    CHECK(Glides(*plan) && plan->glideTo == 108);
    CHECK(plan->curves.a.size() == 2 && plan->curves.a[0].power == 1);
    CHECK(plan->curves.bLowPass[0].value == 1200 && plan->curves.bLowPass[0].power == 4);
    CHECK(plan->curves.b.empty());
    CHECK(Check(*plan, 200, 200).empty());
    CHECK(!PlanFromJson(*ampify::Json::Parse(
        R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"curves":{"volume":[[107]]}})"), &error));
    CHECK(error.find("curves") != std::string::npos);
}
