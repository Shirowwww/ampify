// The move of the artwork layers: the keyframes a script may give, the frames handed to the compositor, who holds the
// layers, and Ampify.artwork.

#include <cmath>
#include <optional>
#include <string>

#include "../../src/core/extensions/script_extension.hpp"
#include "../../src/core/theme/artwork_motion.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace th = ampify::theme;

bool Near(double a, double b, double by = 1e-6) { return std::abs(a - b) <= by; }

std::optional<th::ArtworkTimeline> Read(const std::string& text, std::string* problem = nullptr) {
    std::optional<ampify::Json> json = ampify::Json::Parse(text);
    CHECK(json.has_value());
    std::string reason;
    std::optional<th::ArtworkTimeline> timeline = json ? th::ReadArtworkTimeline(*json, reason) : std::nullopt;
    if (problem) *problem = reason;
    return timeline;
}

th::ArtworkKey Key(double atMs, double scale) {
    th::ArtworkKey key;
    key.atMs = atMs;
    key.pose.scale = scale;
    return key;
}

}  // namespace

TEST_CASE(ArtworkMotion_ClampsAndSortsTheKeyframes) {
    auto timeline = Read(R"([{"at":500,"scale":9,"x":-900,"y":12,"rotate":90,"easing":"ease-out"},{"at":-1e9}])");
    CHECK(timeline && timeline->size() == 2);
    if (!timeline || timeline->size() != 2) return;
    CHECK((*timeline)[0].atMs == -5000 && (*timeline)[0].pose == th::ArtworkPose{});
    CHECK(((*timeline)[1].pose == th::ArtworkPose{2, -200, 12, 45}));
    CHECK((*timeline)[1].easing != (*timeline)[0].easing);
}

TEST_CASE(ArtworkMotion_RefusesWhatIsNotAKeyframe) {
    std::string problem;
    CHECK(!Read("[]", &problem) && problem.find("1 to 128") != std::string::npos);
    CHECK(!Read("{}", &problem));
    CHECK(!Read("[1]", &problem) && problem.find("at") != std::string::npos);
    CHECK(!Read(R"([{"scale":1}])", &problem) && problem.find("at") != std::string::npos);
    // NaN and Infinity reach the kernel as null.
    CHECK(!Read(R"([{"at":0,"scale":null}])", &problem) && problem.find("finite") != std::string::npos);
    CHECK(!Read(R"([{"at":0,"x":"5"}])", &problem));
    CHECK(!Read(R"([{"at":0,"easing":"bounce"}])", &problem) && problem.find("easing") != std::string::npos);
    std::string many = "[";
    for (int i = 0; i < 129; i++) many += std::string(i ? "," : "") + R"({"at":)" + std::to_string(i) + "}";
    CHECK(!Read(many + "]", &problem));
}

TEST_CASE(ArtworkMotion_ATimelineReturnsToRestAfterItsLastKey) {
    const th::ArtworkTimeline timeline{Key(0, 1.2), Key(1000, 1.4)};
    CHECK(Near(th::ArtworkPoseAt(timeline, -50).scale, 1.2));
    CHECK(Near(th::ArtworkPoseAt(timeline, 500).scale, 1.3, 1e-4));
    CHECK(Near(th::ArtworkPoseAt(timeline, 1000).scale, 1.4));
    CHECK((th::ArtworkPoseAt(timeline, 1000 + th::kArtworkReturnMs) == th::ArtworkPose{}));
    CHECK((th::ArtworkPoseAt({}, 10) == th::ArtworkPose{}));
}

TEST_CASE(ArtworkMotion_JoinsATimelineThatHasBegunFromThePoseOnScreen) {
    const th::ArtworkTimeline timeline{Key(-500, 1), Key(500, 1.2), Key(1000, 1)};
    const th::ArtworkTimeline frames = th::ArtworkFrames(timeline, 20);
    // The blend, the two keys left and the return.
    CHECK(frames.size() == 4);
    if (frames.size() != 4) return;
    CHECK(Near(frames[0].atMs, th::kArtworkBlendMs) && Near(frames[0].pose.scale, 1.12, 1e-3));
    CHECK(Near(frames[1].atMs, 480) && Near(frames[1].pose.scale, 1.2));
    CHECK(Near(frames[2].atMs, 980));
    CHECK(Near(frames[3].atMs, 980 + th::kArtworkReturnMs) && frames[3].pose == th::ArtworkPose{});
}

TEST_CASE(ArtworkMotion_ABeatUnderWayIsNotCutShortByTheNextTimeline) {
    // The peak falls within the blend: the layer goes through it, then down.
    const th::ArtworkTimeline frames = th::ArtworkFrames({Key(-30, 1), Key(30, 1.2), Key(290, 1)}, 0);
    CHECK(frames.size() == 3);
    if (frames.size() != 3) return;
    CHECK(Near(frames[0].atMs, 30) && Near(frames[0].pose.scale, 1.2));
    CHECK(Near(frames[1].atMs, 290) && Near(frames[1].pose.scale, 1));
}

TEST_CASE(ArtworkMotion_KeepsTheCurveItJoinsMidway) {
    th::ArtworkTimeline timeline{Key(0, 1), Key(1000, 2)};
    timeline[1].easing = *th::NamedCurve("ease-in");
    for (const th::ArtworkKey& frame : th::ArtworkFrames(timeline, 300)) {
        CHECK(Near(frame.pose.scale, th::ArtworkPoseAt(timeline, frame.atMs + 300).scale, 1e-6));
    }
    // One still to come starts from where the layer stands, on its own curve.
    const th::ArtworkTimeline ahead = th::ArtworkFrames({Key(400, 1.5)}, 0);
    CHECK(ahead.size() == 2 && ahead[0].atMs == 400);
}

TEST_CASE(ArtworkMotion_AlwaysEndsAtRestInOrder) {
    for (double late : {0.0, 90.0, 5000.0}) {
        const th::ArtworkTimeline frames = th::ArtworkFrames({Key(0, 1.5), Key(0, 1), Key(100, 1.1)}, late);
        CHECK(!frames.empty() && frames.back().pose == th::ArtworkPose{});
        for (size_t i = 1; i < frames.size(); i++) CHECK(frames[i].atMs > frames[i - 1].atMs);
    }
    const th::ArtworkTimeline rest = th::ArtworkFrames({}, 0);
    CHECK(rest.size() == 1 && rest[0].pose == th::ArtworkPose{});
}

TEST_CASE(ArtworkMotion_OnlyTheElementThatMovesTheLayersPutsThemToRest) {
    th::ArtworkMotion motion;
    CHECK(!motion.Play("neon", {Key(0, 1.1)}));  // no layer listens
    int main = 0;
    int mini = 0;
    const int listener = motion.Listen([&main] { main++; });
    motion.Listen([&mini] { mini++; });
    CHECK(motion.Play("neon", {Key(0, 1.2)}));
    const std::uint64_t serial = motion.Current().serial;
    motion.Rest("other");
    CHECK(motion.Current().serial == serial && main == 1 && mini == 1);
    motion.Unlisten(listener);
    motion.Rest("neon");
    motion.Rest("neon");  // at rest already
    CHECK(motion.Current().timeline.empty() && motion.Current().serial == serial + 1);
    CHECK(main == 1 && mini == 2);
}

TEST_CASE(ArtworkApi_IsForThemesAndRestsWhenTheScriptStops) {
    ampify::test::ElementFixture<> f;
    th::ArtworkMotion motion;
    motion.Listen([] {});
    f.host.motion = &motion;
    auto extension = f.Make({.id = "ext"}, R"(
        try { Ampify.artwork.play([{ at: 0 }]); } catch (e) { Ampify.log("thrown " + e.name); })");
    CHECK(extension->Start());
    CHECK(f.Logged("[ext] thrown PermissionDenied"));

    auto theme = f.Make({.id = "hazy", .kind = "theme", .extra = R"("colors":"colors.ini")"}, R"(
        for (const bad of [undefined, [], [{ at: NaN }], [{ at: 0, scale: Infinity }]]) {
          try { Ampify.artwork.play(bad); Ampify.log("taken"); } catch (e) { Ampify.log("refused " + e.name); }
        }
        Ampify.log("moves " + Ampify.artwork.play([{ at: 0, scale: 1.1 }, { at: 400, rotate: 2, easing: "ease-out" }]));)");
    CHECK(theme->Start());
    CHECK(f.Logged("[hazy] refused RangeError") && !f.Logged("[hazy] taken"));
    CHECK(f.Logged("[hazy] moves true"));
    CHECK(motion.Current().elementId == "hazy" && motion.Current().timeline.size() == 2);
    theme->Stop();
    CHECK(motion.Current().timeline.empty());
}
