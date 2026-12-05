// Natives of the module airplay (src/core/prelude/airplay.cpp). Permission: airplay.control.

#include "airplay.hpp"

#include "../api/bridge.hpp"
#include "../api/module.hpp"

namespace ampify::natives {

namespace {

constexpr char kPermission[] = "airplay.control";
constexpr size_t kMaxId = 128;
constexpr size_t kMaxPin = 8;

JSValue Text(JSContext* ctx, const std::string& text) { return JS_NewStringLen(ctx, text.data(), text.size()); }

struct AirPlayNatives : ScriptBridge {
    static AirPlayHost* Service(ScriptExtension* ext) { return HostOf(ext).Capability<AirPlayHost>(); }

    AMPIFY_NATIVE(Scan) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        AirPlayHost* host = Service(ext);
        return Text(ctx, host ? host->AirPlayScan(ext->id()) : "[]");
    }

    // native.airplayPair(deviceId, pin): pin "" starts, digits finish.
    AMPIFY_NATIVE(Pair) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        std::string device = String(ctx, argc, argv, 0).value_or("");
        std::string pin = String(ctx, argc, argv, 1).value_or("");
        bool digits = pin.find_first_not_of("0123456789") == std::string::npos;
        if (device.empty() || device.size() > kMaxId || pin.size() > kMaxPin || !digits) {
            return Throw(ctx, "TypeError", "airplay.pair expects a device id and a PIN of digits");
        }
        AirPlayHost* host = Service(ext);
        return JS_NewBool(ctx, host && host->AirPlayPair(ext->id(), device, pin));
    }

    AMPIFY_NATIVE(Connect) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        std::string device = String(ctx, argc, argv, 0).value_or("");
        if (device.empty() || device.size() > kMaxId) return Throw(ctx, "TypeError", "airplay.connect expects a device id");
        AirPlayHost* host = Service(ext);
        return JS_NewBool(ctx, host && host->AirPlayConnect(ext->id(), device));
    }

    AMPIFY_NATIVE(Disconnect) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        if (AirPlayHost* host = Service(ext)) host->AirPlayDisconnect(ext->id());
        return JS_UNDEFINED;
    }

    // native.airplayCommand(name, value): the prelude checked the name and the value.
    AMPIFY_NATIVE(Command) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        AirPlayHost* host = Service(ext);
        std::string command = String(ctx, argc, argv, 0).value_or("");
        return JS_NewBool(ctx, host && host->AirPlayCommand(ext->id(), command, Number(ctx, argc, argv, 1)));
    }

    AMPIFY_NATIVE(NowPlaying) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kPermission, &failure)) return failure;
        AirPlayHost* host = Service(ext);
        return Text(ctx, host ? host->AirPlayNowPlaying(ext->id()) : "null");
    }
};

}  // namespace

void DefineAirPlay(api::NativeScope& scope) {
    scope.Function("airplayScan", AirPlayNatives::Scan, 0);
    scope.Function("airplayPair", AirPlayNatives::Pair, 2);
    scope.Function("airplayConnect", AirPlayNatives::Connect, 1);
    scope.Function("airplayDisconnect", AirPlayNatives::Disconnect, 0);
    scope.Function("airplayCommand", AirPlayNatives::Command, 2);
    scope.Function("airplayNowPlaying", AirPlayNatives::NowPlaying, 0);
    scope.String("airplayOwner", scope.extension().id());
}

void StopAirPlay(ScriptExtension& extension) {
    if (!extension.manifest().HasPermission(kPermission)) return;
    if (AirPlayHost* host = ScriptBridge::HostOf(&extension).Capability<AirPlayHost>()) host->AirPlayStop(extension.id());
}

}  // namespace ampify::natives
