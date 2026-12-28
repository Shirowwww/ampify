// Natives of the module audioSing (src/core/prelude/audio_sing.cpp), through the host's SingHost capability
// (src/core/audio/sing_host.hpp). Permission: audio.sing.
//
// Without the capability nothing throws: set answers false and the state says nothing is known. A missing permission
// throws PermissionDenied as usual.

#include <cmath>
#include <string>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../audio/sing_host.hpp"
#include "../base/json.hpp"
#include "../kit/sing_pack.hpp"

namespace ampify::natives {

namespace {

constexpr const char* kPermission = "audio.sing";

const char* ModeName(audio::SingMode mode) {
    switch (mode) {
        case audio::SingMode::Light: return "light";
        case audio::SingMode::Studio: return "studio";
        default: return "off";
    }
}

const char* PhaseName(audio::SingPhase phase) {
    switch (phase) {
        case audio::SingPhase::Downloading: return "downloading";
        case audio::SingPhase::Loading: return "loading";
        case audio::SingPhase::Buffering: return "buffering";
        case audio::SingPhase::On: return "on";
        case audio::SingPhase::Failed: return "failed";
        default: return "off";
    }
}

const char* ReasonName(audio::SingReason reason) {
    switch (reason) {
        case audio::SingReason::NoGraphicsCard: return "no-graphics-card";
        case audio::SingReason::DownloadFailed: return "download-failed";
        case audio::SingReason::ModelFailed: return "model-failed";
        case audio::SingReason::DolbyAtmos: return "dolby-atmos";
        case audio::SingReason::TooSlow: return "too-slow";
        case audio::SingReason::SampleRate: return "sample-rate";
        default: return "none";
    }
}

const char* ModelName(audio::SingModel model) { return model == audio::SingModel::Precise ? "precise" : "standard"; }

const char* EngineName(audio::SingEngine engine) {
    switch (engine) {
        case audio::SingEngine::DirectMl: return "directml";
        case audio::SingEngine::Cuda: return "cuda";
        case audio::SingEngine::TensorRt: return "tensorrt";
        default: return "auto";
    }
}

std::optional<audio::SingEngine> ParseEngine(const std::string& name) {
    for (audio::SingEngine engine : {audio::SingEngine::Auto, audio::SingEngine::DirectMl, audio::SingEngine::Cuda,
                                     audio::SingEngine::TensorRt}) {
        if (name == EngineName(engine)) return engine;
    }
    return std::nullopt;
}

const char* EngineNoteName(audio::SingEngineNote note) {
    switch (note) {
        case audio::SingEngineNote::DownloadFailed: return "download-failed";
        case audio::SingEngineNote::LoadFailed: return "load-failed";
        default: return "none";
    }
}

std::optional<audio::SingModel> ParseModel(const std::string& name) {
    if (name == "standard") return audio::SingModel::Standard;
    if (name == "precise") return audio::SingModel::Precise;
    return std::nullopt;
}

const sing_pack::Model& PackModel(audio::SingModel model) {
    return model == audio::SingModel::Precise ? sing_pack::kPrecise : sing_pack::kStandard;
}

std::optional<audio::SingMode> ParseMode(const std::string& name) {
    if (name == "off") return audio::SingMode::Off;
    if (name == "light") return audio::SingMode::Light;
    if (name == "studio") return audio::SingMode::Studio;
    return std::nullopt;
}

// Three decimals are plenty for a progress, a voice or a delay, and keep 0.2 as 0.2.
Json Rounded(double value) { return Json(std::round(value * 1000.0) / 1000.0); }

// `available`: whether Studio can run here, null until the engine knows.
Json AvailableJson(audio::SingStudio studio) {
    if (studio == audio::SingStudio::Yes) return Json(true);
    if (studio == audio::SingStudio::No) return Json(false);
    return Json();
}

// `pack`: what the host knows of the asked model's files; without it, nothing is known to be installed and the
// download is the whole of it.
std::string StateJson(const std::optional<audio::SingRequest>& request, const std::optional<audio::SingStatus>& status,
                      const std::optional<SingHost::Pack>& pack) {
    audio::SingRequest asked = request.value_or(audio::SingRequest{});
    const std::uint64_t whole = sing_pack::kRuntime.size + PackModel(asked.model).download.size;
    audio::SingStatus seen = status.value_or(audio::SingStatus{});
    Json::Object members;
    members.emplace_back("available", AvailableJson(seen.studio));
    members.emplace_back("mode", Json(ModeName(asked.mode)));
    members.emplace_back("voice", Rounded(asked.voice));
    members.emplace_back("music", Rounded(asked.music));
    members.emplace_back("model", Json(ModelName(asked.model)));
    members.emplace_back("phase", Json(PhaseName(seen.phase)));
    members.emplace_back("progress", Rounded(seen.progress));
    members.emplace_back("delay", Rounded(seen.delaySeconds));
    members.emplace_back("reason", Json(ReasonName(seen.reason)));
    members.emplace_back("installed", pack ? Json(pack->installed) : Json());
    members.emplace_back("downloadSize", Json(static_cast<double>(pack ? pack->downloadSize : whole)));
    members.emplace_back("engine", Json(EngineName(asked.engine)));
    members.emplace_back("running", seen.engine == audio::SingEngine::Auto ? Json() : Json(EngineName(seen.engine)));
    members.emplace_back("windowMs", Json(std::round(seen.windowMs * 10.0) / 10.0));
    members.emplace_back("engineNote", Json(EngineNoteName(seen.engineNote)));
    members.emplace_back("nvidia", pack ? Json(pack->nvidia) : Json());
    return Json(std::move(members)).Dump();
}

struct SingNatives : ScriptBridge {
    static SingHost* Singer(ScriptExtension* ext) { return HostOf(ext).Capability<SingHost>(); }

    AMPIFY_NATIVE(Set) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        std::optional<audio::SingMode> mode = ParseMode(String(ctx, argc, argv, 0).value_or(""));
        double voice = Number(ctx, argc, argv, 1);
        if (!mode) return Throw(ctx, "RangeError", "sing.set expects a mode: \"off\", \"light\" or \"studio\"");
        std::optional<audio::SingModel> model = ParseModel(String(ctx, argc, argv, 2).value_or(""));
        if (!model) return Throw(ctx, "RangeError", "sing.set expects a model: \"standard\" or \"precise\"");
        if (!std::isfinite(voice) || voice < 0 || voice > 1) {
            return Throw(ctx, "RangeError", "sing.set expects a voice from 0 to 1");
        }
        double music = argc > 3 ? Number(ctx, argc, argv, 3) : 1.0;
        if (!std::isfinite(music) || music < 0 || music > 1) {
            return Throw(ctx, "RangeError", "sing.set expects a music from 0 to 1");
        }
        std::optional<audio::SingEngine> engine = ParseEngine(argc > 4 ? String(ctx, argc, argv, 4).value_or("") : "auto");
        if (!engine) {
            return Throw(ctx, "RangeError", "sing.set expects an engine: \"auto\", \"directml\", \"cuda\" or \"tensorrt\"");
        }
        SingHost* singer = Singer(ext);
        return JS_NewBool(ctx, singer && singer->Set(*mode, voice, *model, music, *engine));
    }

    AMPIFY_NATIVE(ReadState) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        SingHost* singer = Singer(ext);
        std::string json = StateJson(std::nullopt, std::nullopt, std::nullopt);
        if (singer) {
            const std::optional<audio::SingRequest> request = singer->Request();
            const audio::SingModel model = request ? request->model : audio::SingModel::Standard;
            const audio::SingEngine engine = request ? request->engine : audio::SingEngine::Auto;
            json = StateJson(request, singer->Status(), singer->PackFor(model, engine));
        }
        return JS_NewStringLen(ctx, json.data(), json.size());
    }
};

}  // namespace

void DefineAudioSing(api::NativeScope& scope) {
    scope.Function("singSet", SingNatives::Set, 5);
    scope.Function("singState", SingNatives::ReadState, 0);
}

}  // namespace ampify::natives
