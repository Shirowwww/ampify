// Tests of Ampify.audio's analysis, equalizer, loudness and volume, and of Ampify.color, as an extension sees them: a
// script runs in the kernel's engine against the fake host, whose AudioHost is a real AudioEngine fed with
// synthetic signals.

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../../src/core/audio/audio_engine.hpp"
#include "../../src/core/audio/stereo_outputs.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/extensions/script_extension.hpp"
#include "../../src/core/kit/sing_pack.hpp"
#include "../fake_host.hpp"
#include "../pump.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

struct Fixture : ampify::test::ElementFixture<> {
    ampify::audio::AudioEngine engine;

    explicit Fixture(bool withAudio = true) {
        host.process = "engine";  // the audio is rendered in AMPLibraryAgent.exe
        if (withAudio) host.audio = &engine;
    }

    std::unique_ptr<ampify::ScriptExtension> Make(const std::string& id, const std::string& main,
                                               const std::string& permissions) {
        return ElementFixture<>::Make({.id = id, .permissions = permissions}, main);
    }

    size_t Count(const std::string& text) const {
        size_t count = 0;
        for (size_t at = out.str().find(text); at != std::string::npos; at = out.str().find(text, at + 1)) count++;
        return count;
    }

    // `seconds` of the click-track tone, fed to the engine in blocks of 480 frames.
    void Play(double seconds, size_t offset = 0) {
        for (size_t start = 0; start < static_cast<size_t>(seconds * 48000); start += 480) {
            std::vector<float> block = ampify::test::ToneWithClicks(offset + start, 480);
            engine.FeedAnalysis(block.data(), 480, 2, 48000);
        }
    }
};

}  // namespace

TEST_CASE(AudioModule_OnFrameGetsBandsRmsAndPeak) {
    Fixture f;
    auto element = f.Make("frames", R"(
        Ampify.log("subscribed " + Ampify.audio.onFrame((frame) => {
            const loudest = frame.bands.indexOf(Math.max(...frame.bands));
            Ampify.log("frame " + frame.bands.length + " bands, max " + loudest + ", peak " + frame.peak.toFixed(2) +
                    ", rms>0 " + (frame.rms > 0) + ", between 0 and 1 " + frame.bands.every((b) => b >= 0 && b <= 1));
        }));
    )", R"("audio.analyze")");
    CHECK(element->Start());
    CHECK(f.Logged("[frames] subscribed true"));
    f.Play(0.5);
    f.engine.DeliverPending();
    element->Pump();
    CHECK(f.Logged("[frames] frame 16 bands, max 8, peak 0.25, rms>0 true, between 0 and 1 true"));
    element->Stop();
}

TEST_CASE(AudioModule_SlowScriptGetsTheLatestFrameOnly) {
    Fixture f;
    auto element = f.Make("latest", R"(Ampify.audio.onFrame((frame) => Ampify.log("t=" + frame.time.toFixed(2)));)",
                          R"("audio.analyze")");
    CHECK(element->Start());
    f.Play(0.5);
    f.engine.DeliverPending();
    f.Play(0.5, 24000);
    f.engine.DeliverPending();
    element->Pump();
    CHECK(f.Count("[latest] t=") == 1);
    CHECK(f.Logged("[latest] t=1.00"));
    element->Stop();
}

TEST_CASE(AudioModule_AnalyzeGivesTempoLoudnessAndBands) {
    Fixture f;
    auto element = f.Make("analyze", R"(
        const first = Ampify.audio.analyze();
        Ampify.log("before " + first.tempo + " " + first.bands.length + " " + first.frequencies.length);
        setTimeout(() => {
            const result = Ampify.audio.analyze();
            Ampify.log("tempo " + Math.round(result.tempo) + " confidence " + (result.confidence > 0.3) +
                    " loudness " + result.loudness.momentary + "/" + result.loudness.shortTerm +
                    " bands " + result.bands.length);
        }, 10);
    )", R"("audio.analyze")");
    CHECK(element->Start());
    CHECK(f.Logged("[analyze] before null 0 16"));
    f.Play(10);
    f.engine.PublishLoudness({-15.5, -16.25});
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    element->Pump();
    CHECK(f.Logged("[analyze] tempo 120 confidence true loudness -15.5/-16.25 bands 16"));
    element->Stop();
    CHECK(!f.engine.AnalysisWanted());  // the element stopped: nobody needs the analysis now
}

TEST_CASE(AudioModule_LoudnessAndVolumeAreRead) {
    Fixture f;
    f.engine.PublishPlayerVolume(0.42);
    f.engine.PublishLoudness({-9.0, std::nullopt});
    auto element = f.Make("readings", R"(
        const l = Ampify.audio.loudness();
        Ampify.log("loudness " + l.momentary + " " + l.shortTerm + " volume " + Ampify.audio.volume());
    )", R"("audio.analyze", "player.read")");
    CHECK(element->Start());
    CHECK(f.Logged("[readings] loudness -9 null volume 0.42"));
    element->Stop();
}

TEST_CASE(AudioModule_EqualizerBandsAndPresets) {
    Fixture f;
    auto element = f.Make("eq", R"(
        Ampify.log("bands " + Ampify.audio.eq.bands().map((b) => b.frequency + ":" + b.type).join(","));
        Ampify.log("set " + Ampify.audio.eq.setBand(5, 6));
        Ampify.log("1 kHz " + Ampify.audio.eq.bands()[5].gainDb);
        Ampify.log("limit " + Ampify.audio.eq.setBand(0, 40) + " " + Ampify.audio.eq.bands()[0].gainDb);
        try { Ampify.audio.eq.setBand(10, 1); } catch (e) { Ampify.log("out of list " + e.name); }
        try { Ampify.audio.eq.setBand(1.5, 1); } catch (e) { Ampify.log("not whole " + e.name); }
        try { Ampify.audio.eq.preset("unknown"); } catch (e) { Ampify.log("preset " + e.name); }
        Ampify.log("presets " + Ampify.audio.eq.presets().includes("rock"));
        Ampify.log("rock " + Ampify.audio.eq.preset("rock"));
    )", R"("audio.eq")");
    CHECK(element->Start());
    CHECK(f.Logged("[eq] bands 31.25:peaking,62.5:peaking,125:peaking,250:peaking,500:peaking,1000:peaking,"
                   "2000:peaking,4000:peaking,8000:peaking,16000:peaking"));
    CHECK(f.Logged("[eq] set true"));
    CHECK(f.Logged("[eq] 1 kHz 6"));
    CHECK(f.Logged("[eq] limit true 12"));
    CHECK(f.Logged("[eq] out of list RangeError"));
    CHECK(f.Logged("[eq] not whole RangeError"));
    CHECK(f.Logged("[eq] preset RangeError"));
    CHECK(f.Logged("[eq] presets true"));
    CHECK(f.Logged("[eq] rock true"));
    CHECK_NEAR(f.engine.Eq().GainDb(0), ampify::audio::PresetGains("rock")->at(0), 1e-6);
    CHECK(!f.engine.Eq().IsFlat());
    element->Stop();
    CHECK(f.engine.Eq().IsFlat());  // the element that set it stopped: back to a bit-exact passthrough
}

TEST_CASE(AudioModule_PermissionsAreChecked) {
    Fixture f;
    auto element = f.Make("denied", R"(
        for (const [name, call] of [["frames", () => Ampify.audio.onFrame(() => {})], ["analyze", () => Ampify.audio.analyze()],
                                    ["loudness", () => Ampify.audio.loudness()], ["volume", () => Ampify.audio.volume()],
                                    ["eq", () => Ampify.audio.eq.setBand(0, 1)], ["bands", () => Ampify.audio.eq.bands()]]) {
            try { call(); Ampify.log(name + " permis"); } catch (e) { Ampify.log(name + " " + e.name + " " + e.message); }
        }
    )", "");
    CHECK(element->Start());
    CHECK(f.Logged("[denied] frames PermissionDenied missing permission: audio.analyze"));
    CHECK(f.Logged("[denied] analyze PermissionDenied missing permission: audio.analyze"));
    CHECK(f.Logged("[denied] loudness PermissionDenied missing permission: audio.analyze"));
    CHECK(f.Logged("[denied] volume PermissionDenied missing permission: player.read"));
    CHECK(f.Logged("[denied] eq PermissionDenied missing permission: audio.eq"));
    CHECK(f.Logged("[denied] bands PermissionDenied missing permission: audio.eq"));
    CHECK(f.engine.Eq().IsFlat());
    element->Stop();
}

TEST_CASE(AudioModule_WithoutAudioNothingThrows) {
    Fixture f(false);  // the interface process: no AudioHost
    auto element = f.Make("noaudio", R"(
        Ampify.log("subscribed " + Ampify.audio.onFrame(() => {}));
        const result = Ampify.audio.analyze();
        Ampify.log("tempo " + result.tempo + " loudness " + Ampify.audio.loudness().momentary + " volume " + Ampify.audio.volume());
        Ampify.log("eq " + Ampify.audio.eq.setBand(0, 3) + " " + Ampify.audio.eq.bands().length + " " + Ampify.audio.eq.preset("pop"));
    )", R"("audio.analyze", "audio.eq", "player.read")");
    CHECK(element->Start());
    CHECK(f.Logged("[noaudio] subscribed false"));
    CHECK(f.Logged("[noaudio] tempo null loudness null volume null"));
    CHECK(f.Logged("[noaudio] eq false 0 false"));
    CHECK(f.Count("audio analysis is not available") == 1);
    element->Stop();
}

namespace {

// Sing over a block of shared memory held in the test, as the Windows host does it between the two processes.
struct BlockSing : ampify::SingHost {
    ampify::audio::SharedAudio block{};
    BlockSing() { ampify::audio::ClaimShared(block); }
    bool Set(ampify::audio::SingMode mode, double voice, ampify::audio::SingModel model, double music,
             ampify::audio::SingEngine engine) override {
        return ampify::audio::WriteSingRequest(block, mode, voice, model, music, engine);
    }
    std::optional<ampify::audio::SingRequest> Request() override {
        ampify::audio::SingRequest request;
        return ampify::audio::ReadSingRequest(block, request) ? std::optional(request) : std::nullopt;
    }
    std::optional<ampify::audio::SingStatus> Status() override {
        ampify::audio::SingStatus status;
        return ampify::audio::ReadSingStatus(block, status) ? std::optional(status) : std::nullopt;
    }
    std::optional<Pack> pack;
    std::optional<Pack> PackFor(ampify::audio::SingModel, ampify::audio::SingEngine) override { return pack; }
};

// What the state ends with: whether the asked model's files are in place, and how much their download weighs (the
// runtime and the model when the host cannot tell), then the engine asked, the one running and whether NVIDIA's can.
std::string PackPart(const char* installed, std::uint64_t size = ampify::sing_pack::kRuntime.size +
                                                                   ampify::sing_pack::kStandard.download.size,
                     const char* engines = R"("engine":"auto","running":null,"windowMs":0,"engineNote":"none","nvidia":null)") {
    return std::string(R"(,"installed":)") + installed + R"(,"downloadSize":)" + std::to_string(size) + "," + engines +
           "}";
}

}  // namespace

TEST_CASE(AudioSing_SetWritesTheRequestAndStateReadsItBackWithTheEngineStatus) {
    Fixture f(false);
    BlockSing sing;
    f.host.sing = &sing;
    auto element = f.Make("singer", R"(
        const first = Ampify.audio.sing.state();
        Ampify.log("first " + JSON.stringify(first));
        Ampify.log("set " + Ampify.audio.sing.set({ mode: "studio", voice: 0.2 }));
        Ampify.log("then " + JSON.stringify(Ampify.audio.sing.state()));
        Ampify.log("voice only " + Ampify.audio.sing.set({ mode: "light" }) + " " + Ampify.audio.sing.state().voice);
        Ampify.log("singer alone " + Ampify.audio.sing.set({ mode: "light", voice: 1, music: 0.1 }) + " " +
                   Ampify.audio.sing.state().music);
        Ampify.log("music kept " + Ampify.audio.sing.set({ mode: "light", voice: 0.3 }) + " " + Ampify.audio.sing.state().music);
        try { Ampify.audio.sing.set({ mode: "light", music: 2 }); } catch (e) { Ampify.log("refused " + e.message); }
        Ampify.audio.sing.set({ mode: "light", voice: 0.2, music: 1 });
    )", R"("audio.sing")");
    CHECK(element->Start());
    CHECK(f.Logged(R"([singer] first {"available":null,"mode":"off","voice":0,"music":1,"model":"standard","phase":"off","progress":0,"delay":0,"reason":"none")" +
                   PackPart("null")));
    CHECK(f.Logged("[singer] set true"));
    CHECK(f.Logged(R"([singer] then {"available":null,"mode":"studio","voice":0.2,"music":1,"model":"standard","phase":"off","progress":0,"delay":0,"reason":"none")" +
                   PackPart("null")));
    CHECK(f.Logged("[singer] voice only true 0.2"));
    CHECK(f.Logged("[singer] singer alone true 0.1"));
    CHECK(f.Logged("[singer] music kept true 0.1"));  // left out, the music stays as it was
    CHECK(f.Logged("[singer] refused sing.set expects a music from 0 to 1"));

    ampify::audio::WriteSingStatus(sing.block, {ampify::audio::SingMode::Light, ampify::audio::SingPhase::Downloading, 0.42, 0,
                                                 ampify::audio::SingStudio::No, ampify::audio::SingReason::NoGraphicsCard});
    sing.pack = ampify::SingHost::Pack{false, 1234};
    auto reader = f.Make("reader", R"(Ampify.log("status " + JSON.stringify(Ampify.audio.sing.state()));)", R"("audio.sing")");
    CHECK(reader->Start());
    CHECK(f.Logged(R"([reader] status {"available":false,"mode":"light","voice":0.2,"music":1,"model":"standard","phase":"downloading","progress":0.42,"delay":0,"reason":"no-graphics-card")" +
                   PackPart("false", 1234, R"("engine":"auto","running":null,"windowMs":0,"engineNote":"none","nvidia":false)")));
    element->Stop();
    reader->Stop();
}

TEST_CASE(AudioSing_SetRefusesAnUnknownModeOrAVoiceOutOfRange) {
    Fixture f(false);
    BlockSing sing;
    f.host.sing = &sing;
    auto element = f.Make("strict", R"(
        for (const options of [{ mode: "loud", voice: 0.5 }, { mode: "light", voice: 2 }, { mode: "light", voice: "x" },
                               { mode: "studio", voice: 1, model: "best" }, {}, null]) {
            try { Ampify.audio.sing.set(options); Ampify.log("accepted"); } catch (e) { Ampify.log(e.name); }
        }
    )", R"("audio.sing")");
    CHECK(element->Start());
    CHECK(f.Count("[strict] RangeError") == 4);
    CHECK(f.Count("[strict] TypeError") == 2);
    CHECK(!f.Logged("[strict] accepted"));
    element->Stop();
}

TEST_CASE(AudioSing_SetChoosesTheModelAndKeepsItWhenNotGiven) {
    Fixture f(false);
    BlockSing sing;
    f.host.sing = &sing;
    auto element = f.Make("chooser", R"(
        Ampify.audio.sing.set({ mode: "studio", voice: 0.3, model: "precise" });
        Ampify.audio.sing.set({ mode: "light" });
        const state = Ampify.audio.sing.state();
        Ampify.log("model " + state.model + " " + state.mode + " " + state.voice + " " + state.downloadSize);
    )", R"("audio.sing")");
    CHECK(element->Start());
    CHECK(f.Logged("[chooser] model precise light 0.3 " +
                   std::to_string(ampify::sing_pack::kRuntime.size + ampify::sing_pack::kPrecise.download.size)));
    element->Stop();
}

TEST_CASE(AudioSing_SetChoosesTheEngineAndStateSaysWhichOneRuns) {
    Fixture f(false);
    BlockSing sing;
    f.host.sing = &sing;
    sing.pack = ampify::SingHost::Pack{true, 0, true};
    auto element = f.Make("engines", R"(
        Ampify.audio.sing.set({ mode: "studio", voice: 0.3, engine: "tensorrt" });
        Ampify.audio.sing.set({ mode: "studio", voice: 0.3, model: "precise" });
        Ampify.log("asked " + Ampify.audio.sing.state().engine);
        try { Ampify.audio.sing.set({ mode: "studio", engine: "vulkan" }); } catch (e) { Ampify.log(e.name + " " + e.message); }
    )", R"("audio.sing")");
    CHECK(element->Start());
    CHECK(f.Logged("[engines] asked tensorrt"));  // left out, the engine stays as it was
    CHECK(f.Logged(R"([engines] RangeError sing.set expects an engine: "auto", "directml", "cuda" or "tensorrt")"));

    ampify::audio::SingStatus status{ampify::audio::SingMode::Studio, ampify::audio::SingPhase::On, 1, 0.8,
                                     ampify::audio::SingStudio::Yes, ampify::audio::SingReason::None};
    status.engine = ampify::audio::SingEngine::Cuda;
    status.windowMs = 91.26;
    status.engineNote = ampify::audio::SingEngineNote::LoadFailed;
    ampify::audio::WriteSingStatus(sing.block, status);
    auto reader = f.Make("runner", R"(Ampify.log("status " + JSON.stringify(Ampify.audio.sing.state()));)", R"("audio.sing")");
    CHECK(reader->Start());
    CHECK(f.Logged(R"([runner] status {"available":true,"mode":"studio","voice":0.3,"music":1,"model":"precise","phase":"on","progress":1,"delay":0.8,"reason":"none")" +
                   PackPart("true", 0, R"("engine":"tensorrt","running":"cuda","windowMs":91.3,"engineNote":"load-failed","nvidia":true)")));
    element->Stop();
    reader->Stop();
}

TEST_CASE(AudioSing_NeedsItsPermissionAndNothingThrowsWithoutTheCapability) {
    Fixture f(false);
    auto denied = f.Make("sing-denied", R"(
        try { Ampify.audio.sing.state(); Ampify.log("allowed"); } catch (e) { Ampify.log(e.name + " " + e.message); }
    )", "");
    CHECK(denied->Start());
    CHECK(f.Logged("[sing-denied] PermissionDenied missing permission: audio.sing"));

    auto bare = f.Make("sing-bare", R"(
        Ampify.log("set " + Ampify.audio.sing.set({ mode: "light", voice: 0.5 }) + " " + Ampify.audio.sing.state().phase);
    )", R"("audio.sing")");
    CHECK(bare->Start());
    CHECK(f.Logged("[sing-bare] set false off"));
    denied->Stop();
    bare->Stop();
}

TEST_CASE(AudioSing_OnChangeHearsAStatusChangeOnceAndStopsWhenAsked) {
    Fixture f(false);
    BlockSing sing;
    f.host.sing = &sing;
    auto element = f.Make("watcher", R"(
        const stop = Ampify.audio.sing.onChange((state) => Ampify.log("heard " + state.phase));
        globalThis.stopWatching = stop;
    )", R"("audio.sing")");
    CHECK(element->Start());
    ampify::audio::WriteSingStatus(sing.block, {ampify::audio::SingMode::Studio, ampify::audio::SingPhase::On, 1, 0.8,
                                                 ampify::audio::SingStudio::Yes, ampify::audio::SingReason::None});
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("[watcher] heard on"); }));
    element->Pump();
    CHECK(f.Count("[watcher] heard on") == 1);
    element->Stop();
}

namespace {

// The interface process's AudioHost: what the engine shares, read only, with no equalizer bands.
struct ReadOnlyAudio : ampify::audio::AudioEngine {
    ampify::AudioReach Reach() const override { return ampify::AudioReach::AnalysisOnly; }
    std::vector<ampify::EqBandState> EqBands() override { return {}; }
};

}  // namespace

TEST_CASE(AudioModule_ReadOnlyAudioRefusesTheEqualizer) {
    Fixture f(false);
    ReadOnlyAudio audio;
    f.host.audio = &audio;
    auto element = f.Make("readonly", R"(
        Ampify.log("eq " + Ampify.audio.eq.setBand(0, 3) + " " + Ampify.audio.eq.preset("pop"));
    )", R"("audio.eq")");
    CHECK(element->Start());
    CHECK(f.Logged("[readonly] eq false false"));
    CHECK(f.Count("the equalizer is only applied in") == 1);
    CHECK(audio.Eq().IsFlat());
    element->Stop();
}

TEST_CASE(AudioModule_ListenerErrorsAreLoggedAndOthersStillRun) {
    Fixture f;
    auto element = f.Make("guarded", R"(
        Ampify.audio.onFrame(() => { throw new Error("failed"); });
        Ampify.audio.onFrame(() => Ampify.log("second called"));
    )", R"("audio.analyze")");
    CHECK(element->Start());
    f.Play(0.1);
    f.engine.DeliverPending();
    element->Pump();
    CHECK(f.Logged("failed"));
    CHECK(f.Logged("[guarded] second called"));
    CHECK(element->running());
    element->Stop();
}

TEST_CASE(ColorModule_ExtractsTwoColours) {
    Fixture f;
    auto element = f.Make("colors", R"(
        const w = 10, h = 4, pixels = new Uint8Array(w * h * 4);
        for (let i = 0; i < w * h; i++) {
            const red = (i % w) < 7;
            pixels.set(red ? [200, 40, 40, 255] : [40, 70, 200, 255], i * 4);
        }
        const c = Ampify.color.extract(pixels, w, h);
        Ampify.log("colors " + c.PROMINENT + " " + c.palette.map((s) => s.color).join(",") + " " +
                ["VIBRANT", "DARK_VIBRANT", "LIGHT_VIBRANT", "DESATURATED", "VIBRANT_NON_ALARMING"].every((k) => /^#[0-9a-f]{6}$/.test(c[k])));
        Ampify.log("array " + Ampify.color.extract(Array.from(pixels), w, h).PROMINENT);
        Ampify.log("buffer " + Ampify.color.extract(pixels.buffer, w, h).PROMINENT);
        try { Ampify.color.extract("https://exemple.fr/artwork.jpg"); } catch (e) { Ampify.log("address " + e.name); }
        try { Ampify.color.extract(pixels, 3, 3); } catch (e) { Ampify.log("size " + e.name); }
    )", "");
    CHECK(element->Start());
    CHECK(f.Logged("[colors] colors #c82828 #c82828,#2846c8 true"));
    CHECK(f.Logged("[colors] array #c82828"));
    CHECK(f.Logged("[colors] buffer #c82828"));
    CHECK(f.Logged("[colors] address TypeError"));
    CHECK(f.Logged("[colors] size RangeError"));
    element->Stop();
}

namespace {

// Decodes any bytes to a 10 x 4 image, 7 columns red and 3 blue, and keeps what it was given.
struct FakeImages : ampify::ImageHost {
    std::string received;
    uint32_t maxSide = 0;

    std::optional<ampify::RgbaImage> DecodeImage(const std::string& bytes, uint32_t side) override {
        received = bytes;
        maxSide = side;
        if (bytes == "not an image") return std::nullopt;
        ampify::RgbaImage image;
        image.width = 10;
        image.height = 4;
        for (uint32_t i = 0; i < 40; i++) {
            bool red = (i % 10) < 7;
            image.pixels.insert(image.pixels.end(), {static_cast<uint8_t>(red ? 200 : 40), static_cast<uint8_t>(red ? 40 : 70),
                                                     static_cast<uint8_t>(red ? 40 : 200), 255});
        }
        return image;
    }
};

}  // namespace

TEST_CASE(ColorModule_FromArtworkDownloadsDecodesAndExtracts) {
    Fixture f(false);
    FakeImages images;
    f.host.images = &images;
    f.host.httpResponse = {200, "jpeg bytes"};
    auto element = f.Make("artwork", R"(
        Ampify.color.fromArtwork("https://is1-ssl.mzstatic.com/image/thumb/Music/a.jpg/1000x1000bb.jpg")
            .then((c) => Ampify.log("colors " + c.PROMINENT + " " + c.palette.length));
        Ampify.color.fromArtwork("https://example.org/a.jpg").catch((e) => Ampify.log("elsewhere " + e.name));
        Ampify.color.fromArtwork("http://is1-ssl.mzstatic.com/a.jpg").catch((e) => Ampify.log("plain " + e.name));
    )", "");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("colors "); }));
    CHECK(f.Logged("[artwork] colors #c82828 2"));
    CHECK(f.Logged("[artwork] elsewhere TypeError"));
    CHECK(f.Logged("[artwork] plain TypeError"));
    CHECK(images.received == "jpeg bytes");
    CHECK(images.maxSide == 128);
    CHECK(f.host.RequestCount() == 1);  // the refused addresses were never requested
    element->Stop();
}

TEST_CASE(ColorModule_FromArtworkRejectsWithTheReason) {
    Fixture f(false);
    FakeImages images;
    f.host.httpResponse = {404, "missing"};
    auto element = f.Make("artwork-fail", R"(
        const url = "https://is1-ssl.mzstatic.com/a.jpg";
        Ampify.color.fromArtwork(url).catch((e) => Ampify.log("nodecoder " + e.message));
    )", "");
    CHECK(element->Start());
    CHECK(ampify::test::PumpUntil(*element, [&] { return f.Logged("nodecoder "); }));
    CHECK(f.Logged("[artwork-fail] nodecoder color.fromArtwork: images are not decoded by this host"));

    f.host.images = &images;
    auto missing = f.Make("artwork-404", R"(
        Ampify.color.fromArtwork("https://is1-ssl.mzstatic.com/a.jpg").catch((e) => Ampify.log("got " + e.message));
    )", "");
    CHECK(missing->Start());
    CHECK(ampify::test::PumpUntil(*missing, [&] { return f.Logged("[artwork-404] got "); }));
    CHECK(f.Logged("the artwork could not be downloaded (status 404)"));

    f.host.httpResponse = {200, "not an image"};
    auto broken = f.Make("artwork-broken", R"(
        Ampify.color.fromArtwork("https://is1-ssl.mzstatic.com/a.jpg").catch((e) => Ampify.log("got " + e.message));
    )", "");
    CHECK(broken->Start());
    CHECK(ampify::test::PumpUntil(*broken, [&] { return f.Logged("[artwork-broken] got "); }));
    CHECK(f.Logged("the artwork is not an image Windows can read"));
    element->Stop();
    missing->Stop();
    broken->Stop();
}

namespace {

// The cover of the song playing: whatever the test sets before the script asks for it.
struct FakeArtwork : ampify::ArtworkHost {
    std::optional<File> file;
    std::optional<File> CurrentArtwork() override { return file; }
};

}  // namespace

TEST_CASE(ColorModule_PlayingReadsTheCoverOfTheSongNow) {
    Fixture f(false);
    FakeImages images;
    FakeArtwork artwork;
    f.host.images = &images;

    // Without the player.read permission, the request is refused before anything is read. The refusal arrives as a
    // rejection: the request is made through the dispatcher, so a try block around the call does not see it.
    auto denied = f.Make("playing-denied", R"JS(
        Ampify.color.playing().catch((e) => Ampify.log("denied " + e.name));
    )JS", "");
    CHECK(denied->Start());
    CHECK(ampify::test::PumpUntil(*denied, [&] { return f.Logged("[playing-denied] denied "); }));
    CHECK(f.Logged("[playing-denied] denied PermissionDenied"));

    // A host without the cover service says so.
    auto off = f.Make("playing-off", R"JS(
        Ampify.color.playing().catch((e) => Ampify.log("off " + e.message));
    )JS", "\"player.read\"");
    CHECK(off->Start());
    CHECK(ampify::test::PumpUntil(*off, [&] { return f.Logged("[playing-off] off "); }));
    CHECK(f.Logged("color.playing: covers are not read by this host"));

    f.host.artwork = &artwork;
    auto none = f.Make("playing-none", R"JS(
        Ampify.color.playing().then((c) => Ampify.log("nocover " + (c === null)));
    )JS", "\"player.read\"");
    CHECK(none->Start());
    CHECK(ampify::test::PumpUntil(*none, [&] { return f.Logged("[playing-none] nocover "); }));
    CHECK(f.Logged("[playing-none] nocover true"));

    artwork.file = ampify::ArtworkHost::File{"image/png", "jpeg bytes"};
    auto cover = f.Make("playing-cover", R"JS(
        Ampify.color.playing().then((c) => Ampify.log("cover " + c.PROMINENT + " " + c.palette.length));
    )JS", "\"player.read\"");
    CHECK(cover->Start());
    CHECK(ampify::test::PumpUntil(*cover, [&] { return f.Logged("[playing-cover] cover "); }));
    CHECK(f.Logged("[playing-cover] cover #c82828 2"));
    CHECK(images.received == "jpeg bytes");

    artwork.file = ampify::ArtworkHost::File{"image/png", "not an image"};
    auto broken = f.Make("playing-broken", R"JS(
        Ampify.color.playing().catch((e) => Ampify.log("broken " + e.message));
    )JS", "\"player.read\"");
    CHECK(broken->Start());
    CHECK(ampify::test::PumpUntil(*broken, [&] { return f.Logged("[playing-broken] broken "); }));
    CHECK(f.Logged("color.playing: the cover is not an image Windows can read"));

    denied->Stop();
    off->Stop();
    none->Stop();
    cover->Stop();
    broken->Stop();
}

namespace {

// Apple's queue as the mixer sees it, recording what it is asked.
struct RecordingMixer : ampify::AutoMixHost {
    std::vector<bool> stereo;
    std::vector<std::string> cancels;
    ampify::AutoMixState State() override { return {}; }
    std::string Schedule(const ampify::automix::MixPlan&) override { return "not in this test"; }
    void Cancel(const std::string& reason) override { cancels.push_back(reason); }
    std::uint64_t Plans() override { return 0; }
    void PreferStereo(bool want) override { stereo.push_back(want); }
};

}  // namespace

// AutoMix asks for the songs' stereo versions to mix songs that have a Dolby Atmos version; stopped, it gives Apple's
// choice back, as it does with a plan.
TEST_CASE(AutoMixModule_PreferStereoReachesTheMixerAndEndsWithTheElement) {
    Fixture f(false);
    RecordingMixer mixer;
    f.host.automix = &mixer;
    auto element = f.Make("mixer", R"(
        Ampify.log("asked " + Ampify.automix.preferStereo(true));
    )", R"("audio.mix")");
    CHECK(element->Start());
    CHECK(f.Logged("[mixer] asked true"));
    CHECK(mixer.stereo == std::vector<bool>{true});

    element->Stop();

    CHECK((mixer.stereo == std::vector<bool>{true, false}));
    CHECK(mixer.cancels.empty());  // no plan of its own to cancel
}

TEST_CASE(AutoMixModule_PreferStereoNeedsItsPermissionAndAnAudioProcess) {
    Fixture f(false);
    auto denied = f.Make("no-mix", R"(
        try { Ampify.automix.preferStereo(true); Ampify.log("allowed"); } catch (e) { Ampify.log(e.name); }
    )", R"("storage")");
    auto elsewhere =
        f.Make("elsewhere", R"(Ampify.log("asked " + Ampify.automix.preferStereo(true));)", R"("audio.mix")");
    CHECK(denied->Start());
    CHECK(elsewhere->Start());
    CHECK(f.Logged("[no-mix] PermissionDenied"));
    CHECK(f.Logged("[elsewhere] asked false"));
    denied->Stop();
    elsewhere->Stop();
}

TEST_CASE(StereoOutputs_AreThoseSetToStereo) {
    CHECK(ampify::audio::OutputKey("{0.0.0.00000000}.{A1B2C3D4-0000-1111-2222-333344445555}") ==
          "a1b2c3d4-0000-1111-2222-333344445555");
    CHECK(ampify::audio::OutputKey("").empty());
    CHECK(ampify::audio::OutputKey("Speakers").empty());

    ampify::Settings settings;
    settings.Set("apple.atmos.a1b2", "stereo");
    settings.Set("apple.atmos.c3d4", "apple");
    settings.Set("apple.atmos.e5f6", "loud");  // written by hand: the default
    settings.Set("apple.atmos.", "stereo");
    CHECK(ampify::audio::StereoOutputs(settings) == (std::set<std::string>{"a1b2"}));
}
