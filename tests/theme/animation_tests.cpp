// Tests of theme animations: the @keyframes blocks of user.css, the `animation` property, and the text a backend
// decodes (src/core/theme/animation.hpp).

#include <string>
#include <vector>

#include "../../src/core/theme/animation.hpp"
#include "../../src/core/theme/builtins.hpp"
#include "../../src/core/theme/css.hpp"
#include "../test.hpp"

namespace th = ampify::theme;

namespace {

using Channel = th::AnimationTrack::Channel;

th::KeyframeSets Sets() {
    th::KeyframeSets sets;
    sets["spin"] = {{Channel::Rotation, {{1, 360, 0}}}};
    sets["fade"] = {{Channel::Opacity, {{0, 0, 0}, {1, 1, 0}}}};
    sets["still"] = {};
    return sets;
}

// The animations of a value, or none when it does not convert (the problem then goes to `problem`).
std::vector<th::Animation> Animations(std::string_view raw, std::string* problem = nullptr) {
    std::string reason;
    std::optional<std::string> text = th::AnimationValue(raw, Sets(), &reason);
    if (problem) *problem = reason;
    if (!text) return {};
    std::optional<std::vector<th::Animation>> decoded = th::DecodeAnimations(*text);
    CHECK(decoded.has_value());
    return decoded.value_or(std::vector<th::Animation>{});
}

std::string Problem(std::string_view raw) {
    std::string problem;
    std::optional<std::string> text = th::AnimationValue(raw, Sets(), &problem);
    CHECK(!text.has_value());
    return problem;
}

}  // namespace

TEST_CASE(Keyframes_StylesheetReadsTheStopsAndTheirOffsets) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@keyframes spin { from { transform: rotate(0deg) } to { transform: rotate(360deg) } }\n"
        "@-webkit-keyframes pulse {\n"
        "    0%, 100% { opacity: 1 }\n"
        "    50% { opacity: .4 }\n"
        "}\n"
        "Grid { animation: spin 2s }\n");

    CHECK(sheet.problems.empty());
    CHECK(sheet.rules.size() == 1);
    CHECK(sheet.keyframes.size() == 2);
    if (sheet.keyframes.size() != 2) return;
    const th::Keyframes& spin = sheet.keyframes[0];
    CHECK(spin.name == "spin" && spin.line == 1 && spin.stops.size() == 2);
    if (spin.stops.size() == 2) {
        CHECK(spin.stops[0].offsets == std::vector<double>{0});
        CHECK(spin.stops[1].offsets == std::vector<double>{1});
        CHECK(spin.stops[1].declarations.size() == 1 && spin.stops[1].declarations[0].value == "rotate(360deg)");
    }
    const th::Keyframes& pulse = sheet.keyframes[1];
    CHECK(pulse.name == "pulse" && pulse.stops.size() == 2);
    if (pulse.stops.size() == 2) {
        CHECK(pulse.stops[0].offsets == (std::vector<double>{0, 1}));
        CHECK(pulse.stops[1].offsets == std::vector<double>{0.5});
        CHECK(pulse.stops[1].line == 4);
        CHECK(pulse.stops[1].declarations.size() == 1 && pulse.stops[1].declarations[0].property == "opacity");
    }
}

TEST_CASE(Keyframes_BadStopsAndPlacesAreReportedAndSkipped) {
    th::Stylesheet sheet = th::ParseThemeStylesheet(
        "@keyframes a { middle { opacity: 1 } 120% { opacity: 0 } 50% { opacity: .5 } }\n"
        "@keyframes { from { opacity: 0 } }\n"
        "@media (max-width: 900px) { @keyframes b { to { opacity: 1 } } }\n"
        "Grid { width: 1 }\n");

    CHECK(sheet.keyframes.size() == 1);  // a, with its one good stop
    if (!sheet.keyframes.empty()) CHECK(sheet.keyframes[0].stops.size() == 1);
    CHECK(sheet.problems.size() == 4);  // middle, 120%, a block without a name, one inside @media
    CHECK(sheet.rules.size() == 1);
}

TEST_CASE(Animation_ReadsTheShorthandInAnyOrder) {
    std::vector<th::Animation> spin = Animations("spin 2s linear infinite");
    CHECK(spin.size() == 1);
    if (spin.size() == 1) {
        CHECK(spin[0].durationMs == 2000 && spin[0].delayMs == 0);
        CHECK(spin[0].iterations == 0);
        CHECK(spin[0].easing == (std::array<double, 4>{0, 0, 1, 1}));
        CHECK(spin[0].tracks == Sets()["spin"]);
    }
    CHECK(Animations("infinite linear 2s spin") == spin);

    std::vector<th::Animation> plain = Animations("fade 500ms");
    CHECK(plain.size() == 1);
    if (plain.size() == 1) {
        CHECK(plain[0].iterations == 1 && plain[0].direction == th::Animation::Direction::Normal);
        CHECK(!plain[0].fillBackwards && !plain[0].fillForwards);
        CHECK(plain[0].easing == (std::array<double, 4>{0.25, 0.1, 0.25, 1}));  // ease
    }

    std::vector<th::Animation> full = Animations("fade 1.5s ease-in-out .2s 3 alternate both");
    CHECK(full.size() == 1);
    if (full.size() == 1) {
        CHECK(full[0].durationMs == 1500 && full[0].delayMs == 200 && full[0].iterations == 3);
        CHECK(full[0].direction == th::Animation::Direction::Alternate);
        CHECK(full[0].fillBackwards && full[0].fillForwards);
        CHECK(full[0].easing == (std::array<double, 4>{0.42, 0, 0.58, 1}));
    }
    std::vector<th::Animation> curve = Animations("fade 1s cubic-bezier(0.2, 0.8, 0.2, 1) forwards running");
    CHECK(curve.size() == 1 && curve[0].easing == (std::array<double, 4>{0.2, 0.8, 0.2, 1}));
    CHECK(curve.size() == 1 && curve[0].fillForwards && !curve[0].fillBackwards);

    std::vector<th::Animation> both = Animations("spin 20s linear infinite, fade 300ms ease-out");
    CHECK(both.size() == 2);
    if (both.size() == 2) CHECK(both[1].tracks == Sets()["fade"] && both[1].durationMs == 300);

    std::string problem;
    std::optional<std::string> none = th::AnimationValue("none", Sets(), &problem);
    CHECK(none && none->empty());
}

TEST_CASE(Animation_PlayingHoldsAnEndlessAnimationWhileNoSongPlays) {
    std::vector<th::Animation> record = Animations("spin 24s linear infinite playing");
    CHECK(record.size() == 1 && record[0].whilePlaying && record[0].iterations == 0);
    std::vector<th::Animation> plain = Animations("spin 24s linear infinite");
    CHECK(plain.size() == 1 && !plain[0].whilePlaying);

    CHECK(Problem("spin 2s playing").find("infinite") != std::string::npos);
    CHECK(Problem("spin 2s infinite playing playing").find("two play states") != std::string::npos);
}

TEST_CASE(Animation_OnBeatTakesItsTimeFromTheMusic) {
    std::vector<th::Animation> pulse = Animations("fade on-beat");
    CHECK(pulse.size() == 1 && pulse[0].onBeat && pulse[0].iterations == 0);
    if (pulse.size() == 1) CHECK(pulse[0].easing == (std::array<double, 4>{0, 0, 1, 1}));
    std::vector<th::Animation> both = Animations("spin 24s linear infinite playing, fade ease-out on-beat");
    CHECK(both.size() == 2 && both[0].whilePlaying && !both[0].onBeat && both[1].onBeat && !both[1].whilePlaying);

    std::vector<th::Animation> slow = Animations("fade on-beat 900ms");
    CHECK(slow.size() == 1 && slow[0].durationMs == 900 && slow[0].iterations == 0);
    std::vector<th::Animation> swing = Animations("spin on-beat alternate");
    CHECK(swing.size() == 1 && swing[0].onBeat && swing[0].direction == th::Animation::Direction::Alternate);
    CHECK(swing.size() == 1 && pulse.size() == 1 && swing[0].durationMs > pulse[0].durationMs);

    for (const char* refused : {"fade on-beat 1s 2s", "fade on-beat infinite", "fade on-beat reverse",
                                "fade on-beat alternate-reverse", "fade on-beat forwards"}) {
        CHECK(Problem(refused).find("follows the music") != std::string::npos);
    }
    CHECK(Problem("fade on-beat 0s").find("above 0") != std::string::npos);
    CHECK(Problem("fade on-beat playing").find("two play states") != std::string::npos);
    CHECK(Problem("on-beat").find("name") != std::string::npos);
}

TEST_CASE(Animation_OnSongBeatIsAnOnBeatThatFollowsTheSongsOwnBeats) {
    std::vector<th::Animation> pulse = Animations("fade on-song-beat 700ms, spin on-beat alternate");
    CHECK(pulse.size() == 2 && pulse[0].onBeat && pulse[0].songBeat && pulse[0].durationMs == 700);
    CHECK(pulse.size() == 2 && pulse[1].onBeat && !pulse[1].songBeat);
    CHECK(Problem("fade on-song-beat infinite").find("on-song-beat follows the music") != std::string::npos);
    CHECK(Problem("fade on-beat on-song-beat").find("two play states") != std::string::npos);
}

TEST_CASE(Animation_TheBeatGoesOnTopOfTheOtherAnimations) {
    th::Animation pulse;
    pulse.onBeat = true;
    pulse.easing = {0, 0, 1, 1};
    pulse.tracks = {{Channel::Opacity, {{1, 0.5, 0}}}, {Channel::Scale, {{1, 1.1, 1.1}}}, {Channel::Rotation, {{1, 4, 0}}}};
    const std::vector<th::ChannelValue> own{{Channel::Opacity, 0.8, 0}, {Channel::Scale, 1, 1}, {Channel::Rotation, 0, 0}};
    const auto near = [](double a, double b) { return a > b - 1e-6 && a < b + 1e-6; };

    std::vector<th::ChannelValue> values{{Channel::Scale, 1.2, 1.2}};  // a drift, already there
    th::AddBeat(pulse, 1, own, values);
    CHECK(values.size() == 3);
    for (const th::ChannelValue& value : values) {
        if (value.channel == Channel::Scale) CHECK(near(value.x, 1.32) && near(value.y, 1.32));
        if (value.channel == Channel::Opacity) CHECK(near(value.x, 0.4));
        if (value.channel == Channel::Rotation) CHECK(near(value.x, 4));
    }
    // Two loops on one channel: the last value is the one the element shows, so it takes the beat.
    std::vector<th::ChannelValue> twice{{Channel::Scale, 1.5, 1.5}, {Channel::Scale, 1.2, 1.2}};
    th::AddBeat(pulse, 1, own, twice);
    CHECK(near(twice[1].x, 1.32) && near(twice[1].y, 1.32));

    std::vector<th::ChannelValue> rest;
    th::AddBeat(pulse, 0, own, rest);
    CHECK(rest.size() == 3);
    for (const th::ChannelValue& value : rest) {
        if (value.channel == Channel::Scale) CHECK(near(value.x, 1));
        if (value.channel == Channel::Opacity) CHECK(near(value.x, 0.8));
        if (value.channel == Channel::Rotation) CHECK(near(value.x, 0));
    }
}

TEST_CASE(Animation_AMoveTooSmallToSeeIsNotShown) {
    const std::vector<th::ChannelValue> rest{{Channel::Scale, 1, 1}};
    CHECK(th::Shows({}, rest, 100, 100));  // nothing shown yet
    CHECK(!th::Shows(rest, rest, 100, 100));
    // The same step of the scale: a tenth of a pixel on a small cover, a whole one behind the window.
    const std::vector<th::ChannelValue> grown{{Channel::Scale, 1.001, 1.001}};
    CHECK(!th::Shows(rest, grown, 100, 100));
    CHECK(th::Shows(rest, grown, 1000, 1000));
    CHECK(th::Shows({{Channel::Rotation, 0, 0}}, {{Channel::Rotation, 0.1, 0}}, 100, 100));
    CHECK(!th::Shows({{Channel::Rotation, 0, 0}}, {{Channel::Rotation, 0.05, 0}}, 100, 100));
    CHECK(th::Shows({{Channel::Opacity, 1, 0}}, {{Channel::Opacity, 0.99, 0}}, 1, 1));
    CHECK(th::Shows({{Channel::Translation, 0, 0}}, {{Channel::Translation, 0, 0.2}}, 1, 1));
}

TEST_CASE(Animation_RefusesWhatItCannotRunWithTheReason) {
    CHECK(Problem("spin").find("duration") != std::string::npos);
    CHECK(Problem("2s linear").find("name") != std::string::npos);
    CHECK(Problem("ghost 2s").find("ghost") != std::string::npos);
    CHECK(Problem("still 2s").find("animates nothing") != std::string::npos);
    CHECK(Problem("spin 2s steps(4)").find("steps") != std::string::npos);
    CHECK(Problem("spin 0s").find("above 0") != std::string::npos);
    CHECK(Problem("spin 200s").find("120 s") != std::string::npos);
    CHECK(Problem("spin 2s 1.5").find("whole number") != std::string::npos);
    CHECK(Problem("spin 2s paused").find("paused") != std::string::npos);
    CHECK(Problem("spin 2s -1s").find("delay") != std::string::npos);
    CHECK(Problem("spin 2s cubic-bezier(2, 0, 1, 1)").find("cubic-bezier") != std::string::npos);
    CHECK(Problem("spin 2s fade").find("two names") != std::string::npos);
    CHECK(Problem("spin 2s 1s 3s").find("third") != std::string::npos);
    CHECK(Problem("spin 1s, spin 1s, spin 1s, spin 1s, spin 1s").find("4") != std::string::npos);
}

TEST_CASE(Animation_TheEncodedTextReadsBack) {
    th::Animation first;
    first.durationMs = 1250;
    first.delayMs = 40;
    first.iterations = 0;
    first.direction = th::Animation::Direction::AlternateReverse;
    first.fillBackwards = true;
    first.easing = {0.1, 0.7, 0.3, 1};
    first.tracks = {{Channel::Opacity, {{0, 1, 0}, {0.5, 0.25, 0}}},
                    {Channel::Scale, {{0, 1, 1}, {1, 1.05, 0.95}}},
                    {Channel::Rotation, {{1, -90, 0}}},
                    {Channel::Translation, {{0.3, 4, -2.5}}}};
    th::Animation second;
    second.durationMs = 300;
    second.fillForwards = true;
    second.tracks = {{Channel::Opacity, {{1, 0, 0}}}};
    th::Animation third = first;
    third.whilePlaying = true;
    th::Animation fourth = first;
    fourth.onBeat = true;

    std::string text = th::EncodeAnimations({first, second, third, fourth});
    std::optional<std::vector<th::Animation>> decoded = th::DecodeAnimations(text);
    CHECK(decoded && *decoded == (std::vector<th::Animation>{first, second, third, fourth}));
    CHECK(th::EncodeAnimations({}).empty());
    CHECK(th::DecodeAnimations("") && th::DecodeAnimations("")->empty());
    CHECK(!th::DecodeAnimations("not an animation").has_value());
    CHECK(!th::DecodeAnimations("100;0;1;normal;none;0,0,1,1;wobble=0:1").has_value());
}

namespace {

// The value of the one track of `animation` at `ms`, with the element's own values at 0.
double At(const th::Animation& animation, double ms) {
    std::vector<th::ChannelValue> values = th::SampleAnimation(animation, ms, {});
    CHECK(values.size() == 1);
    return values.empty() ? -1 : values.front().x;
}

bool Near(double a, double b) { return a > b - 0.01 && a < b + 0.01; }

}  // namespace

TEST_CASE(SampleAnimation_AnEndlessTurnGoesRoundAndRoundFromTheElementsOwnAngle) {
    std::vector<th::Animation> spin = Animations("spin 24s linear infinite");
    CHECK(spin.size() == 1);
    if (spin.empty()) return;
    CHECK(Near(At(spin[0], 0), 0));
    CHECK(Near(At(spin[0], 6000), 90));
    CHECK(Near(At(spin[0], 30000), 90));
    std::vector<th::ChannelValue> tilted = th::SampleAnimation(spin[0], 0, {{Channel::Rotation, 45, 0}});
    CHECK(tilted.size() == 1 && Near(tilted[0].x, 45));
}

TEST_CASE(SampleAnimation_AlternateGoesBackOnEveryOtherRound) {
    std::vector<th::Animation> fade = Animations("fade 1s linear infinite alternate");
    CHECK(fade.size() == 1);
    if (fade.empty()) return;
    CHECK(Near(At(fade[0], 250), 0.25));
    CHECK(Near(At(fade[0], 1250), 0.75));
    std::vector<th::Animation> reverse = Animations("fade 1s linear infinite reverse");
    CHECK(!reverse.empty() && Near(At(reverse[0], 250), 0.75));
}

TEST_CASE(SampleAnimation_EasingAndDelayFollowCss) {
    std::vector<th::Animation> eased = Animations("fade 1s ease infinite");
    CHECK(!eased.empty() && Near(At(eased[0], 500), 0.8024));
    std::vector<th::Animation> late = Animations("fade 1s linear 2s infinite");
    CHECK(!late.empty());
    if (late.empty()) return;
    std::vector<th::ChannelValue> waiting = th::SampleAnimation(late[0], 1000, {{Channel::Opacity, 0.6, 0}});
    CHECK(waiting.size() == 1 && Near(waiting[0].x, 0.6));
    CHECK(Near(At(late[0], 2500), 0.5));
}
