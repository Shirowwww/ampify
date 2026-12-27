// The effects of a remix (remix_fx, comb_reverb) and the plan that names them (remix_plan). The figures given with a
// tolerance are what Apple's AURemixFX answered to the same sound at the same settings.
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "../../src/core/automix/mix_plan.hpp"
#include "../../src/core/automix/remix_fx.hpp"
#include "../test.hpp"

using namespace ampify::automix;

namespace {

constexpr double kTempo = 122;

// `sound` (stereo) through the effects, which are told `at(seconds)` before each block.
std::vector<float> Through(std::vector<float> sound, int rate, const std::function<RemixSettings(double)>& at, size_t block = 128) {
    RemixFx fx(rate, kTempo);
    const size_t frames = sound.size() / 2;
    for (size_t done = 0; done < frames; done += block) {
        fx.Run(&sound[done * 2], std::min(block, frames - done), at(static_cast<double>(done) / rate));
    }
    return sound;
}

std::vector<float> Click(int rate, double seconds, double at) {
    std::vector<float> sound(static_cast<size_t>(seconds * rate) * 2);
    const auto frame = static_cast<size_t>(at * rate);
    sound[frame * 2] = sound[frame * 2 + 1] = 1;
    return sound;
}

std::vector<float> Steady(int rate, double seconds, float level) {
    return std::vector<float>(static_cast<size_t>(seconds * rate) * 2, level);
}

// A sound no two pieces of which are alike.
std::vector<float> Noise(int rate, double seconds) {
    std::vector<float> sound(static_cast<size_t>(seconds * rate) * 2);
    std::uint32_t seed = 12345;
    for (float& sample : sound) {
        seed = seed * 1664525u + 1013904223u;
        sample = static_cast<float>(static_cast<std::int32_t>(seed)) / 2147483648.0f * 0.25f;
    }
    return sound;
}

RemixSettings Filtered(bool high, double hertz, double resonance) {
    RemixSettings now;
    now.filters[0] = {true, high, hertz, resonance};
    return now;
}

}  // namespace

TEST_CASE(AutoMixRemix_ItsFiltersAnswerAClickAsApplesDo) {
    const auto low = Through(Click(48000, 1.2, 1), 48000, [](double) { return Filtered(false, 1000, 0); });
    const double lowLeft[] = {0.011077, 0.025886, 0.038415, 0.048745, 0.056984}, lowRight[] = {0.012692, 0.0295, 0.043507};
    for (size_t i = 0; i < 5; i++) CHECK_NEAR(low[(48000 + i) * 2], lowLeft[i], 2e-5);
    for (size_t i = 0; i < 3; i++) CHECK_NEAR(low[(48000 + i) * 2 + 1], lowRight[i], 2e-5);  // its cutoff is a little higher

    const auto peaked = Through(Click(44100, 1.2, 1), 44100, [](double) { return Filtered(false, 3000, 0.3); });
    const double peak[] = {0.111784, 0.225943, 0.272536, 0.262245, 0.212111};
    for (size_t i = 0; i < 5; i++) CHECK_NEAR(peaked[(44100 + i) * 2], peak[i], 2e-4);

    const auto high = Through(Click(44100, 1.2, 1), 44100, [](double) { return Filtered(true, 300, 0.3); });
    CHECK_NEAR(high[44100 * 2], 0.979543, 2e-5);
    CHECK_NEAR(high[44101 * 2], -0.031401, 2e-5);
}

TEST_CASE(AutoMixRemix_ItsReverbAnswersAClickAsApplesDoesAtBothRates) {
    auto answer = [](int rate) {
        return Through(Click(rate, 4, 1), rate, [](double t) {
            RemixSettings now;
            now.reverb = {t >= 0.2, 6, 1, 1};
            return now;
        });
    };
    auto energy = [](const std::vector<float>& sound, int rate, double from, double to) {
        double sum = 0;
        for (auto i = static_cast<size_t>((1 + from) * rate) * 2; i < static_cast<size_t>((1 + to) * rate) * 2; i++) sum += static_cast<double>(sound[i]) * sound[i];
        return 10 * std::log10(sum);
    };
    // Its first reflections come at other frames at 44.1 kHz than the same times would give.
    const auto at48 = answer(48000), at44 = answer(44100);
    CHECK(at48[48000 * 2] == 1 && at44[44100 * 2] == 1);
    CHECK_NEAR(at48[(48000 + 866) * 2], 0.033763, 2e-5);
    CHECK_NEAR(at48[(48000 + 1660) * 2], 0.025783, 2e-5);
    CHECK_NEAR(at48[(48000 + 1411) * 2 + 1], 0.027955, 2e-5);
    CHECK_NEAR(at44[(44100 + 795) * 2], 0.03667, 2e-5);
    CHECK_NEAR(at44[(44100 + 1524) * 2], 0.028003, 2e-5);
    CHECK_NEAR(at44[(44100 + 1295) * 2 + 1], 0.030361, 2e-5);
    CHECK_NEAR(energy(at48, 48000, 0.1, 1), -8.93, 0.05);
    CHECK_NEAR(energy(at48, 48000, 2, 3), -30.58, 0.05);
    CHECK_NEAR(energy(at44, 44100, 0.1, 1), -8.77, 0.05);
    CHECK_NEAR(energy(at44, 44100, 2, 3), -30.82, 0.05);
}

TEST_CASE(AutoMixRemix_ItsDelayRepeatsOnTheBeatAndDarkens) {
    for (const int rate : {48000, 44100}) {
        const auto out = Through(Click(rate, 2.2, 1), rate, [](double t) {
            RemixSettings now;
            now.delay = {t >= 0.2, 0.75, 0.5, 1};
            return now;
        });
        const auto back = static_cast<size_t>(0.75 * 60 / kTempo * rate), at = static_cast<size_t>(rate);
        for (size_t i = 1; i < back; i++) CHECK(out[(at + i) * 2] == 0);
        CHECK_NEAR(out[(at + back) * 2], rate == 48000 ? 0.555869 : 0.586374, 2e-4);
        CHECK_NEAR(out[(at + back + 1) * 2], rate == 48000 ? 0.680825 : 0.692803, 2e-4);
        CHECK_NEAR(out[(at + 2 * back) * 2], rate == 48000 ? 0.105361 : 0.117227, 2e-4);
    }
}

TEST_CASE(AutoMixRemix_ItsGateClosesHalfWayThroughEachBeat) {
    const auto out = Through(Steady(48000, 3, 0.25f), 48000, [](double t) {
        RemixSettings now;
        now.gate = {t >= 0.2, 1, 1};
        return now;
    });
    const double beat = 60 / kTempo;
    auto at = [&](double beats) { return out[static_cast<size_t>(beats * beat * 48000) * 2] / 0.25; };
    for (const int n : {2, 5}) {  // counted from the first frame the effects were given
        CHECK_NEAR(at(n + 0.2), 1, 1e-6);
        CHECK_NEAR(at(n + 0.5), 0.5, 1e-3);
        CHECK_NEAR(at(n + 0.7), 0, 1e-6);
        CHECK_NEAR(at(n + 0.975), 0.5, 1e-3);
    }
}

// The piece it repeats is the one that plays as it comes on, and stays the same however long that lasts.
TEST_CASE(AutoMixRemix_ItsRepeaterPlaysOnePieceOverAndOver) {
    constexpr int kRate = 48000;
    const std::vector<float> song = Noise(kRate, 20);
    const auto out = Through(song, kRate, [](double t) {
        RemixSettings now;
        now.repeater = {t >= 1.9, t < 10 ? 2.0 : 0.5};
        return now;
    });
    const double beat = 60 / kTempo * kRate;
    // Two beats from the grid point before 1.95 s: beat 2 on.
    auto differs = [&](double beats, double source) {
        double most = 0;
        const auto to = static_cast<size_t>(std::llround(beats * beat));
        const auto from = static_cast<size_t>(std::llround(to - (beats - source) * beat));
        for (size_t i = 0; i < 2000; i++) most = std::max(most, std::abs(static_cast<double>(out[(to + i) * 2]) - song[(from + i) * 2]));
        return most;
    };
    CHECK(differs(1, 1) == 0);
    CHECK(differs(4.5, 2.5) < 1e-6);
    CHECK(differs(9.0, 3.0) < 1e-6);
    CHECK(differs(18.5, 2.5) < 1e-6);
    // Then the half beat that played as it came on, 1.95 s in.
    CHECK(differs(30.1, 3.6) < 1e-6);
    CHECK(differs(36.6, 3.6) < 1e-6);
}

// A song that comes in within a piece has nothing before its first frame to repeat: its first whole piece is taken.
TEST_CASE(AutoMixRemix_ItsRepeaterOnFromALateStartRepeatsNoSilence) {
    constexpr int kRate = 48000;
    const double beat = 60 / kTempo * kRate;
    auto silent = [&](double late) {  // frames of the repeats all but silent, for a start `late` beats into a piece
        std::vector<float> out = Steady(kRate, 6, 0.5f);
        RemixFx fx(kRate, kTempo);
        for (size_t done = 0; done < out.size() / 2; done += 128) {
            const double beats = late + static_cast<double>(done) / beat;
            RemixSettings now;
            now.repeater = {true, beats < 6 ? 0.5 : 0.25};
            fx.Place(beats);
            fx.Run(&out[done * 2], std::min<size_t>(128, out.size() / 2 - done), now);
        }
        size_t count = 0;
        for (auto i = static_cast<size_t>(1.1 * beat); i < out.size() / 2; i++) count += out[i * 2] < 0.05f;
        return count;
    };
    // On the piece's very start, each turn still fades in from the silence before the song.
    const size_t usual = silent(0);
    for (const double late : {0.12, 0.3, 0.45}) CHECK(silent(late) <= usual);
}

TEST_CASE(AutoMixRemix_TheEffectsFollowEachOtherInTheOrderTheyComeOn) {
    // A click in a gate's silence: a delay after the gate has nothing to repeat, one before it does.
    auto repeats = [](double gateFrom, double delayFrom) {
        const double beat = 60 / kTempo;
        const auto out = Through(Click(48000, 3, 2.7 * beat), 48000, [&](double t) {
            RemixSettings now;
            now.gate = {t >= gateFrom, 1, 1};
            now.delay = {t >= delayFrom, 0.75, 0, 1};
            return now;
        });
        double most = 0;
        for (auto i = static_cast<size_t>(3.3 * beat * 48000); i < out.size() / 2; i++) most = std::max(most, std::abs(static_cast<double>(out[i * 2])));
        return most;
    };
    CHECK(repeats(0.2, 0.4) == 0);
    CHECK(repeats(0.3, 0.3) == 0);  // together: the gate first
    CHECK(repeats(0.4, 0.2) > 0.3);
}

TEST_CASE(AutoMixRemix_LeavesASongAloneUntilAnEffectIsOnAndAfter) {
    const std::vector<float> song = Noise(44100, 3);
    const auto out = Through(song, 44100, [](double t) {
        RemixSettings now;
        const bool on = t >= 1 && t < 2;
        now.filters[0] = {on, true, 800, 0};
        now.repeater = {on, 0.5};
        now.gate = {on, 1, 1};
        now.flanger = {on, 16, 0.5, 0.5, 0.3, 0.5};
        now.delay = {on, 0.75, 0.5, 0.5};
        now.reverb = {on, 6, 0.5, 0.8};
        return now;
    });
    const size_t first = 44100 / 128 * 128, gone = static_cast<size_t>(2.06 * 44100);
    CHECK(std::equal(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(first * 2), song.begin()));
    CHECK(std::equal(out.begin() + static_cast<std::ptrdiff_t>(gone * 2), out.end(), song.begin() + static_cast<std::ptrdiff_t>(gone * 2)));
    for (const float sample : out) REQUIRE(std::isfinite(sample) && std::abs(sample) < 4);
}

TEST_CASE(AutoMixRemix_WithoutATempoOrARateDoesNothing) {
    for (RemixFx fx : {RemixFx(), RemixFx(0, 120), RemixFx(48000, 0)}) {
        std::vector<float> song = Noise(48000, 0.1);
        const std::vector<float> before = song;
        CHECK(fx.Empty());
        fx.Run(song.data(), song.size() / 2, Filtered(true, 5000, 0));
        CHECK(song == before);
    }
}

namespace {

const std::string kPlan = R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]],"remix":{"tempo":122,"current":{
    "filters":[{"from":102,"type":"high","hertz":[[102,20,-2],[106,1000]],"resonance":[[102,0.3]]}],
    "repeater":{"from":103,"to":107,"beats":[[103,4],[105,2],[106,1]]},
    "gate":{"from":103,"beats":1,"depth":[[102,0],[108,1]]},
    "flanger":{"from":104,"beats":16,"feedback":0.5,"depth":0.3,"center":0.5,"mix":[[104,0],[108,0.6]]},
    "delay":{"from":103,"beats":0.75,"feedback":0.5,"level":[[105,0],[107,0.5]]},
    "reverb":{"from":104,"seconds":18,"level":0.8,"send":[[104,0],[106,1]]}},
    "next":{"filters":[{"from":100,"type":"low","hertz":[[100,200,4],[104,20000]]}]}}})";

std::optional<MixPlan> Read(const std::string& text) {
    std::string error;
    const std::optional<ampify::Json> json = ampify::Json::Parse(text);
    return json ? PlanFromJson(*json, &error) : std::nullopt;
}

}  // namespace

TEST_CASE(AutoMixRemix_APlanSaysWhatEachEffectDoesWhen) {
    const std::optional<MixPlan> plan = Read(kPlan);
    REQUIRE(plan && plan->remix);
    CHECK(Check(*plan, 200, 200).empty());
    const RemixSettings early = SettingsAt(plan->remix->current, 101), late = SettingsAt(plan->remix->current, 105);
    CHECK(!early.filters[0].on && !early.repeater.on && !early.gate.on && !early.flanger.on && !early.delay.on && !early.reverb.on);
    CHECK(late.filters[0].on && late.filters[0].high && !late.filters[1].on);
    CHECK_NEAR(late.filters[0].hertz, 20 + 980 * (1 - 0.25 * 0.25), 1e-9);
    CHECK(late.filters[0].resonance == 0.3);
    CHECK(late.repeater.on && late.repeater.beats == 2);
    CHECK(SettingsAt(plan->remix->current, 106.5).repeater.beats == 1);
    CHECK(!SettingsAt(plan->remix->current, 107).repeater.on);
    CHECK_NEAR(late.gate.depth, 0.5, 1e-9);
    CHECK_NEAR(late.flanger.mix, 0.15, 1e-9);
    CHECK(late.delay.on && late.delay.level == 0);
    CHECK_NEAR(late.reverb.send, 0.5, 1e-9);
    CHECK(late.reverb.seconds == 18 && late.reverb.wet == 0.8);
    const RemixSettings next = SettingsAt(plan->remix->next, 102);
    CHECK(next.filters[0].on && !next.filters[0].high);
    CHECK_NEAR(next.filters[0].hertz, 200 + 19800 / 16.0, 1e-9);
    CHECK(!Read(R"({"next":"B","bStart":30,"keys":[[100,1,0],[108,0,1]]})")->remix);
}

TEST_CASE(AutoMixRemix_APlanThatDoesNotFitIsRefused) {
    auto with = [](const std::string& from, const std::string& to) {
        std::string text = kPlan;
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        return text.replace(at, from.size(), to);
    };
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {R"("tempo":122,)", ""}, {R"("type":"high")", R"("type":"band")"}, {R"("hertz":[[102,20,-2],[106,1000]],)", ""},
             {R"("depth":[[102,0],[108,1]])", R"("depth":1)"}, {R"("seconds":18,)", ""}, {"[[103,4],[105,2],[106,1]]", "[]"}}) {
        CHECK(!Read(with(from, to)).has_value());
    }
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {R"("tempo":122)", R"("tempo":5)"}, {R"("from":102)", R"("from":99)"}, {"[106,1000]", "[106,30000]"},
             {R"("to":107)", R"("to":109)"}, {"[103,4]", "[103,9]"}, {"[105,2]", "[103,2]"}, {R"("beats":0.75)", R"("beats":5)"},
             {R"("feedback":0.5,"level")", R"("feedback":1,"level")"}, {R"("center":0.5)", R"("center":2)"}, {"[106,1]", "[109,1]"}}) {
        const std::optional<MixPlan> plan = Read(with(from, to));
        REQUIRE(plan.has_value());
        CHECK(!Check(*plan, 200, 200).empty());
    }
    // On a next song whose speed moves, nothing that counts beats.
    MixPlan glide = *Read(kPlan);
    glide.rate = 1.1;
    glide.glideTo = 108;
    CHECK(Check(glide, 200, 200).empty());
    glide.remix->next.gate.emplace().from = 102;
    CHECK(!Check(glide, 200, 200).empty());
    MixPlan cut = *Read(kPlan);
    cut.keys = {{100, 1, 0}, {100, 0, 1}};
    CHECK(!Check(cut, 200, 200).empty());
}
