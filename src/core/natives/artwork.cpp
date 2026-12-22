// Natives of the module artwork (src/core/prelude/artwork.cpp): the move of the theme's own artwork layers
// (src/core/theme/artwork_motion.hpp). For themes only, without a permission: it moves what their user.css drew.

#include <optional>
#include <string>
#include <utility>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/json.hpp"
#include "../theme/artwork_motion.hpp"

namespace ampify::natives {

struct ArtworkNatives : ScriptBridge {
    static bool RequireTheme(JSContext* ctx, ScriptExtension* ext, JSValue* failure) {
        if (ext->manifest().kind == ElementKind::Theme) return true;
        *failure = Throw(ctx, "PermissionDenied", "Ampify.artwork is for themes: it moves their own artwork layers");
        return false;
    }

    // native.artworkPlay(keyframesJson): whether a layer is there to move. A RangeError for keyframes that do not read.
    AMPIFY_NATIVE(ArtworkPlay) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!RequireTheme(ctx, ext, &failure)) return failure;
        const std::optional<Json> keyframes = Json::Parse(String(ctx, argc, argv, 0).value_or(""));
        std::string problem = "keyframes is a list of poses";
        std::optional<theme::ArtworkTimeline> timeline =
            keyframes ? theme::ReadArtworkTimeline(*keyframes, problem) : std::nullopt;
        if (!timeline) return Throw(ctx, "RangeError", "artwork.play: " + problem);
        auto* host = HostOf(ext).Capability<theme::ArtworkMotionHost>();
        return JS_NewBool(ctx, host && host->Play(ext->id(), *std::move(timeline)));
    }

    AMPIFY_NATIVE(ArtworkRest) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!RequireTheme(ctx, ext, &failure)) return failure;
        if (auto* host = HostOf(ext).Capability<theme::ArtworkMotionHost>()) host->Rest(ext->id());
        return JS_UNDEFINED;
    }
};

void DefineArtwork(api::NativeScope& scope) {
    scope.Function("artworkPlay", ArtworkNatives::ArtworkPlay, 1);
    scope.Function("artworkRest", ArtworkNatives::ArtworkRest, 0);
}

void StopArtwork(ScriptExtension& extension) {
    Host& host = ScriptBridge::HostOf(&extension);
    if (auto* motion = host.Capability<theme::ArtworkMotionHost>()) motion->Rest(extension.id());
}

}  // namespace ampify::natives
