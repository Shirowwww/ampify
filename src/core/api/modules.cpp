// The list of the modules that make the Ampify object, and the assembly of the prelude from their fragments.
//
// To add a module `foo`: write core/prelude/foo.cpp (kFoo, the JavaScript) and, when it needs the kernel,
// core/natives/foo.cpp (DefineFoo, plus StartFoo or StopFoo when needed); declare them below; add one line to
// kModules. Both files go in cmake/sources/<package>.cmake. Guide: CONTRIBUTING.md, "Add an API module".

#include "module.hpp"

#include "../extensions/script_extension.hpp"

namespace ampify {

namespace prelude {
extern const char kFrameHead[];
extern const char kFrameTail[];
extern const char kCore[];
extern const char kConfig[];
extern const char kStorage[];
extern const char kPlayer[];
extern const char kAudio[];
extern const char kKeyboard[];
extern const char kNotify[];
extern const char kHttp[];
extern const char kIcons[];
extern const char kUri[];
extern const char kTimers[];
extern const char kConsole[];
extern const char kUi[];
extern const char kAudioAnalysis[];
extern const char kAudioSing[];
extern const char kColor[];
extern const char kMusic[];
extern const char kReact[];
extern const char kCrypto[];
extern const char kI18n[];
extern const char kDiscord[];
extern const char kTray[];
extern const char kMidi[];
extern const char kRemote[];
extern const char kFs[];
extern const char kPicture[];
}  // namespace prelude

namespace natives {
void DefineCore(api::NativeScope& scope);
void DefineConfig(api::NativeScope& scope);
void DefineStorage(api::NativeScope& scope);
void StartStorage(ScriptExtension& extension);
void StopStorage(ScriptExtension& extension);
void DefinePlayer(api::NativeScope& scope);
void DefineAudio(api::NativeScope& scope);
void StopAudio(ScriptExtension& extension);
void DefineKeyboard(api::NativeScope& scope);
void StopKeyboard(ScriptExtension& extension);
void DefineNotify(api::NativeScope& scope);
void DefineHttp(api::NativeScope& scope);
void DefineTimers(api::NativeScope& scope);
void DefineUi(api::NativeScope& scope);
void StartUi(ScriptExtension& extension);
void StopUi(ScriptExtension& extension);
void DefineAudioAnalysis(api::NativeScope& scope);
void StopAudioAnalysis(ScriptExtension& extension);
void DefineAudioSing(api::NativeScope& scope);
void DefineColor(api::NativeScope& scope);
void DefineMusic(api::NativeScope& scope);
void DefineReact(api::NativeScope& scope);
void DefineCrypto(api::NativeScope& scope);
void DefineI18n(api::NativeScope& scope);
void DefineDiscord(api::NativeScope& scope);
void StopDiscord(ScriptExtension& extension);
void DefineTray(api::NativeScope& scope);
void StopTray(ScriptExtension& extension);
void DefineMidi(api::NativeScope& scope);
void StopMidi(ScriptExtension& extension);
void DefineRemote(api::NativeScope& scope);
void StopRemote(ScriptExtension& extension);
void DefineFs(api::NativeScope& scope);
void DefinePicture(api::NativeScope& scope);
}  // namespace natives

namespace prelude { extern const char kLink[]; }
namespace natives { void DefineLink(api::NativeScope& scope); void StartLink(ScriptExtension& extension); }
namespace prelude { extern const char kKit[]; }
namespace natives { void DefineKit(api::NativeScope& scope); void StopKit(ScriptExtension& extension); }
namespace prelude { extern const char kFonts[]; }
namespace natives { void DefineFonts(api::NativeScope& scope); }
namespace prelude { extern const char kLibrary[]; }
namespace natives { void DefineLibrary(api::NativeScope& scope); }
namespace prelude { extern const char kPlaylists[]; }
namespace natives { void DefinePlaylists(api::NativeScope& scope); }
namespace prelude { extern const char kAutoMix[]; }
namespace natives { void DefineAutoMix(api::NativeScope& scope); void StopAutoMix(ScriptExtension& extension); }
namespace prelude { extern const char kClipboard[]; }
namespace natives { void DefineClipboard(api::NativeScope& scope); }
namespace prelude { extern const char kAirPlay[]; }
namespace natives { void DefineAirPlay(api::NativeScope& scope); void StopAirPlay(ScriptExtension& extension); }
namespace prelude { extern const char kSpotify[]; }
namespace natives { void DefineSpotify(api::NativeScope& scope); void StopSpotify(ScriptExtension& extension); }
namespace prelude { extern const char kArtwork[]; }
namespace natives { void DefineArtwork(api::NativeScope& scope); void StopArtwork(ScriptExtension& extension); }

namespace api {

namespace {

// Prelude order: a module sees what the modules above it added, and Ampify lists its members in this order.
// Columns: name, prelude fragment, natives, start hook, stop hook.
const ApiModule kModules[] = {
    {"core", prelude::kCore, natives::DefineCore, nullptr, nullptr},
    {"config", prelude::kConfig, natives::DefineConfig, nullptr, nullptr},
    {"storage", prelude::kStorage, natives::DefineStorage, natives::StartStorage, natives::StopStorage},
    {"player", prelude::kPlayer, natives::DefinePlayer, nullptr, nullptr},
    {"audio", prelude::kAudio, natives::DefineAudio, nullptr, natives::StopAudio},
    {"audioAnalysis", prelude::kAudioAnalysis, natives::DefineAudioAnalysis, nullptr, natives::StopAudioAnalysis},
    {"audioSing", prelude::kAudioSing, natives::DefineAudioSing, nullptr, nullptr},
    {"keyboard", prelude::kKeyboard, natives::DefineKeyboard, nullptr, natives::StopKeyboard},
    {"notify", prelude::kNotify, natives::DefineNotify, nullptr, nullptr},
    {"http", prelude::kHttp, natives::DefineHttp, nullptr, nullptr},
    {"icons", prelude::kIcons, nullptr, nullptr, nullptr},
    {"uri", prelude::kUri, nullptr, nullptr, nullptr},
    {"color", prelude::kColor, natives::DefineColor, nullptr, nullptr},
    {"music", prelude::kMusic, natives::DefineMusic, nullptr, nullptr},
    {"artwork", prelude::kArtwork, natives::DefineArtwork, nullptr, natives::StopArtwork},
    {"fonts", prelude::kFonts, natives::DefineFonts, nullptr, nullptr},
    {"timers", prelude::kTimers, natives::DefineTimers, nullptr, nullptr},
    {"console", prelude::kConsole, nullptr, nullptr, nullptr},
    {"ui", prelude::kUi, natives::DefineUi, natives::StartUi, natives::StopUi},
    {"link", prelude::kLink, natives::DefineLink, natives::StartLink, nullptr},
    {"react", prelude::kReact, natives::DefineReact, nullptr, nullptr},
    {"crypto", prelude::kCrypto, natives::DefineCrypto, nullptr, nullptr},
    {"i18n", prelude::kI18n, natives::DefineI18n, nullptr, nullptr},
    {"discord", prelude::kDiscord, natives::DefineDiscord, nullptr, natives::StopDiscord},
    {"tray", prelude::kTray, natives::DefineTray, nullptr, natives::StopTray},
    {"midi", prelude::kMidi, natives::DefineMidi, nullptr, natives::StopMidi},
    {"remote", prelude::kRemote, natives::DefineRemote, nullptr, natives::StopRemote},
    {"fs", prelude::kFs, natives::DefineFs, nullptr, nullptr},
    {"picture", prelude::kPicture, natives::DefinePicture, nullptr, nullptr},
    {"library", prelude::kLibrary, natives::DefineLibrary, nullptr, nullptr},
    {"playlists", prelude::kPlaylists, natives::DefinePlaylists, nullptr, nullptr},
    {"clipboard", prelude::kClipboard, natives::DefineClipboard, nullptr, nullptr},
    {"kit", prelude::kKit, natives::DefineKit, nullptr, natives::StopKit},
    {"automix", prelude::kAutoMix, natives::DefineAutoMix, nullptr, natives::StopAutoMix},
    {"airplay", prelude::kAirPlay, natives::DefineAirPlay, nullptr, natives::StopAirPlay},
    {"spotify", prelude::kSpotify, natives::DefineSpotify, nullptr, natives::StopSpotify},
};

}  // namespace

std::span<const ApiModule> Modules() { return kModules; }

const std::string& Prelude() {
    static const std::string text = [] {
        std::string out = prelude::kFrameHead;
        for (const ApiModule& module : kModules) {
            if (!module.prelude) continue;
            out += "\n  // ---- Module ";
            out += module.name;
            out += "\n  {";
            out += module.prelude;
            out += "  }\n";
        }
        out += prelude::kFrameTail;
        return out;
    }();
    return text;
}

const std::string& CompiledPrelude() {
    static const std::string bytecode = js::Compile(Prelude(), "ampify-prelude.js");
    return bytecode;
}

JSValue MakeNatives(JSContext* ctx, ScriptExtension& extension) {
    JSValue natives = JS_NewObject(ctx);
    NativeScope scope(ctx, natives, extension);
    for (const ApiModule& module : kModules) {
        if (module.defineNatives) module.defineNatives(scope);
    }
    return natives;
}

}  // namespace api
}  // namespace ampify
