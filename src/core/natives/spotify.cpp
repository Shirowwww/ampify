// Natives of the module spotify (src/core/prelude/spotify.cpp). Permission: spotify.control.

#include "spotify.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>

#include "../api/bridge.hpp"
#include "../api/dispatch_names.hpp"
#include "../api/module.hpp"
#include "../base/json.hpp"

namespace ampify {

namespace {

constexpr std::string_view kTrackPrefix = "spotify:track:";
constexpr std::size_t kTrackIdLength = 22;
constexpr std::size_t kMaxTracks = 10;  // of one look-up
constexpr std::size_t kMaxSearchBytes = 300;
constexpr std::int64_t kMaxPositionMs = 24 * 60 * 60 * 1000;

bool IsAsciiLetterOrDigit(char letter) {
    return (letter >= '0' && letter <= '9') || (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}

bool IsTrack(std::string_view uri) {
    if (!uri.starts_with(kTrackPrefix)) return false;
    const std::string_view id = uri.substr(kTrackPrefix.size());
    return id.size() == kTrackIdLength && std::ranges::all_of(id, IsAsciiLetterOrDigit);
}

std::optional<std::vector<std::string>> LookUp(std::string_view uris) {
    std::vector<std::string> arguments{"lookup"};
    while (!uris.empty()) {
        const std::size_t end = std::min(uris.find(' '), uris.size());
        if (!IsTrack(uris.substr(0, end)) || arguments.size() > kMaxTracks) return std::nullopt;
        arguments.emplace_back(uris.substr(0, end));
        uris.remove_prefix(std::min(end + 1, uris.size()));
    }
    if (arguments.size() == 1) return std::nullopt;
    arguments.insert(arguments.end(), {"--fields", "duration,content_ratings", "--format", "json"});
    return arguments;
}

// Words to look for. One that starts with a hyphen would be read as an option.
bool IsSearch(std::string_view words) {
    const auto control = [](char letter) { return static_cast<unsigned char>(letter) < 0x20 || letter == 0x7F; };
    return !words.empty() && words.size() <= kMaxSearchBytes && words.front() != '-' && std::ranges::none_of(words, control);
}

bool IsPosition(std::string_view text) {
    std::int64_t ms = -1;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), ms);
    return error == std::errc() && end == text.data() + text.size() && ms >= 0 && ms <= kMaxPositionMs;
}

}  // namespace

std::optional<std::vector<std::string>> SpotifyArguments(std::string_view action, std::string_view argument) {
    using Arguments = std::vector<std::string>;
    const std::string text(argument);
    if (action == "lookup") return LookUp(argument);
    if (action == "play" && IsTrack(argument)) return Arguments{"play", text};
    if (action == "seek" && IsPosition(argument)) return Arguments{"seek", text};
    if (action == "search" && IsSearch(argument)) {
        return Arguments{"search", text, "--type", "track", "--limit", std::to_string(kMaxTracks), "--format", "json"};
    }
    if (!argument.empty()) return std::nullopt;
    if (action == "pause" || action == "resume") return Arguments{std::string(action)};
    if (action == "devices") return Arguments{"devices", "list", "--format", "json"};
    static constexpr std::array<std::string_view, 3> kQuestions = {"status", "me", "now-playing"};
    if (std::ranges::find(kQuestions, action) == kQuestions.end()) return std::nullopt;
    return Arguments{std::string(action), "--format", "json"};
}

namespace natives {

namespace {

constexpr char kSpotifyPermission[] = "spotify.control";

// Who asks: an app and an extension may share an id.
std::string OwnerOf(const ScriptExtension& extension) { return extension.manifest().Ref().HostId(); }

struct SpotifyNatives : ScriptBridge {
    static SpotifyHost::Done Reports(ScriptExtension* ext, double id) {
        return [ext, id](int code, const std::string& out) {
            ext->DeliverEvent(dispatch::kSpotifyDone,
                              Json(Json::Object{{"id", id}, {"code", static_cast<double>(code)}, {"out", out}}).Dump());
        };
    }

    // native.spotifyRun(id, action, argument): the answer comes through dispatch.spotifyDone.
    AMPIFY_NATIVE(Run) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kSpotifyPermission, &failure)) return failure;
        double id = 0;
        if (argc < 2 || JS_ToFloat64(ctx, &id, argv[0]) != 0) return Throw(ctx, "TypeError", "spotify: invalid call");
        const std::string action = String(ctx, argc, argv, 1).value_or("");
        std::optional<std::vector<std::string>> arguments =
            SpotifyArguments(action, String(ctx, argc, argv, 2).value_or(""));
        if (!arguments) return Throw(ctx, "TypeError", "spotify." + action + ": invalid argument");
        SpotifyHost* host = HostOf(ext).Capability<SpotifyHost>();
        if (!host) {
            Reports(ext, id)(-1, "");
            return JS_UNDEFINED;
        }
        host->RunSpotify(OwnerOf(*ext), std::move(*arguments), Reports(ext, id));
        return JS_UNDEFINED;
    }

    // native.spotifyMute(id, muted)
    AMPIFY_NATIVE(Mute) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        if (!Require(ctx, ext, kSpotifyPermission, &failure)) return failure;
        double id = 0;
        if (argc < 2 || JS_ToFloat64(ctx, &id, argv[0]) != 0) return Throw(ctx, "TypeError", "spotify.mute: invalid call");
        const bool muted = JS_ToBool(ctx, argv[1]) > 0;
        if (SpotifyHost* host = HostOf(ext).Capability<SpotifyHost>()) {
            host->MuteSpotify(OwnerOf(*ext), muted, Reports(ext, id));
        } else {
            Reports(ext, id)(-1, "");
        }
        return JS_UNDEFINED;
    }
};

}  // namespace

void DefineSpotify(api::NativeScope& scope) {
    scope.Function("spotifyRun", SpotifyNatives::Run, 3);
    scope.Function("spotifyMute", SpotifyNatives::Mute, 2);
}

void StopSpotify(ScriptExtension& extension) {
    if (!extension.manifest().HasPermission(kSpotifyPermission)) return;
    if (SpotifyHost* host = ScriptBridge::HostOf(&extension).Capability<SpotifyHost>()) host->Forget(OwnerOf(extension));
}

}  // namespace natives

}  // namespace ampify
