// The Ampify object is assembled from one prelude fragment and one natives file per module (src/core/api/modules.cpp).
// These tests pin what an extension sees, so that moving code between modules cannot change the API.

#include <filesystem>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

#include "../../src/core/api/bridge.hpp"
#include "../../src/core/api/dispatch_names.hpp"
#include "../../src/core/api/module.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/extensions/script_extension.hpp"
#include "../fake_host.hpp"
#include "../pump.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

struct Fixture : ampify::test::ElementFixture<> {
    std::unique_ptr<ampify::ScriptExtension> Make(const std::string& id, const std::string& main,
                                               const std::string& permissions = "") {
        return ElementFixture<>::Make({.id = id, .permissions = permissions}, main);
    }

    // The text of the first journal line that starts with `[id] prefix`, without the prefix.
    std::string Line(const std::string& id, const std::string& prefix) const {
        const std::string marker = "[" + id + "] " + prefix;
        std::istringstream lines(out.str());
        for (std::string line; std::getline(lines, line);) {
            size_t at = line.find(marker);
            if (at != std::string::npos) return line.substr(at + marker.size());
        }
        return {};
    }
};

// Describes each member of Ampify, two levels further down: type (functions with their arity, "p" when they can be
// constructed, and their name), and "!" when frozen. One journal line per member and per global, plus the member
// order, so that a new module adds members without touching the expectations below. Those were taken from the
// single-file prelude, before it was split into modules.
const char* const kDescribeSurface = R"(
    const kind = (v) => typeof v === "function" ? "f" + v.length + (v.prototype ? "p" : "") + "=" + v.name : typeof v;
    const frozen = (v) => (typeof v === "object" || typeof v === "function") && Object.isFrozen(v) ? "!" : "";
    const show = (v, depth) => {
        let s = kind(v) + frozen(v);
        if (depth > 0 && typeof v === "object" && v !== null) {
            s += "{" + Object.keys(v).map((k) => k + ":" + show(v[k], depth - 1)).join(",") + "}";
        }
        return s;
    };
    Ampify.log("frozen " + Object.isFrozen(Ampify));
    Ampify.log("order " + Object.keys(Ampify).join(","));
    for (const key of Object.keys(Ampify)) Ampify.log("member " + key + " = " + show(Ampify[key], 2));
    for (const name of ["setTimeout", "setInterval", "clearTimeout", "clearInterval", "queueMicrotask", "console"]) {
        Ampify.log("global " + name + " = " + show(globalThis[name], 1));
    }
)";

struct Expected {
    const char* name;
    const char* description;
};

const Expected kMembers[] = {
    {"version", "string"},
    {"kitApi", "string"},
    {"process", "string"},
    {"locale", "string"},
    {"storefront", "string"},
    {"log", "f1=log"},
    {"onStop", "f1=onStop"},
    {"config", "object!{get:f2=get,set:f2=set}"},
    {"storage", "object!{get:f2=get,set:f2=set,remove:f1=remove,clear:f0=clear}"},  // clear added in kitApi 1.x
    // toggle, queue, lyrics, shuffle, repeat, setVolume, skipForward to decreaseVolume added in kitApi 1.x, compatible additions
    {"player", "object!{state:f0=state,on:f2=on,off:f2=off,play:f0=play,pause:f0=pause,next:f0=next,previous:f0=previous,"
               "seek:f1=seek,toggle:f0=toggle,shuffle:f0=shuffle,repeat:f0=repeat,setShuffle:f1=setShuffle,"
               "toggleShuffle:f0=toggleShuffle,setRepeat:f1=setRepeat,toggleRepeat:f0=toggleRepeat,"
               "setVolume:f1=setVolume,setRate:f2=setRate,rate:f0=rate,preservesPitch:f0=preservesPitch,"
               "skipForward:f1=skipForward,skipBack:f1=skipBack,progress:f0=progress,"
               "formatTime:f1=formatTime,muted:f0=muted,setMute:f1=setMute,toggleMute:f0=toggleMute,"
               "increaseVolume:f1=increaseVolume,decreaseVolume:f1=decreaseVolume,lyrics:f0=lyrics,artwork:f0=artwork,"
               "queue:object!{list:f0=list,add:f2=add,remove:f1=remove,move:f2=move}}"},
    {"audio", "object!{setGainDb:f1=setGainDb,onFrame:f1=onFrame,analyze:f0=analyze,loudness:f0=loudness,"
              "volume:f0=volume,eq:object!{setBand:f2=setBand,preset:f1=preset,reset:f0=reset,bands:f0=bands,"
              "presets:f0=presets},sing:object!{set:f1=set,state:f0=state,onChange:f1=onChange}}"},
    {"keyboard", "object!{bind:f2=bind,unbind:f1=unbind}"},  // unbind added in kitApi 1.x
    {"notify", "f1="},
    // post, put, patch, del, postForm, gifFromVideo, webpFromVideo and open added in kitApi 1.x, compatible additions
    {"http", "object!{get:f1=get,post:f2=post,put:f2=put,patch:f2=patch,del:f1=del,postForm:f2=postForm,"
             "gifFromVideo:f1=gifFromVideo,webpFromVideo:f1=webpFromVideo,open:f1=open}"},
    {"icons", "object!{get:f1=get,names:f0=names}"},
    {"uri", "object!{parse:f1=parse,build:f3=build,isSong:f1=isSong,isAlbum:f1=isAlbum,isPlaylist:f1=isPlaylist,"
            "isArtist:f1=isArtist,isStation:f1=isStation}"},  // the predicates added in kitApi 1.x
    {"color", "object!{extract:f3=extract,fromArtwork:f1=fromArtwork,playing:f0=playing}"},
    {"music", "object!{analysis:f1=analysis,twin:f1=twin,find:f1=find,mood:f2=mood,beat:f1=beat}"},
    {"artwork", "object!{play:f1=play,rest:f0=rest}"},
    {"fonts", "object!{roles:f0=roles,style:f1=style}"},
    // setLabel, setActive, setDisabled, playbar.mark, readout and onHover, panel.onClose, the removes, popup.show and
    // close, title.get and reset, miniPlayer, animatedCover added in kitApi 1.x, compatible additions
    {"ui", "object!{topbar:object!{addButton:f1=addButton,remove:f1=remove},"
           "playbar:object!{addButton:f1=addButton,remove:f1=remove,mark:f3=mark,readout:f1=readout,onHover:f1=onHover,audioBadge:f1=audioBadge},sidebar:object!{addItem:f1=addItem,remove:f1=remove},"
           "menu:object!{addItem:f2=addItem,remove:f1=remove},popup:object!{open:f1=open,show:f2=show,close:f1=close},"
           "fullscreen:object!{open:f1=open,close:f0=close,onClose:f1=onClose},applePlayer:object!{open:f0=open},"
           "miniPlayer:object!{open:f0=open,close:f0=close,toggle:f0=toggle,set:f1=set},animatedCover:object!{set:f1=set},"
           "panel:object!{register:f2=register,remove:f1=remove,onClose:f2=onClose},"
           "page:object!{register:f2=register},title:object!{set:f1=set,get:f0=get,reset:f0=reset},"
           "setLabel:f2=setLabel,setActive:f2=setActive,setDisabled:f2=setDisabled,navigate:f1=navigate,goTo:f1=goTo}"},
    {"picture", "object!{draw:f1=draw}"},
    // added in kitApi 1.x, preferStereo after Ampify 1.5.1
    {"automix", "object!{state:f0=state,schedule:f1=schedule,cancel:f1=cancel,preferStereo:f1=preferStereo}"},
    // added in kitApi 1.x
    {"airplay", "object!{scan:f0=scan,pair:f2=pair,connect:f1=connect,disconnect:f0=disconnect,nowPlaying:f0=nowPlaying,"
                "play:f0=play,pause:f0=pause,playPause:f0=playPause,next:f0=next,previous:f0=previous,"
                "setVolume:f1=setVolume,on:f2=on}"},
};

const Expected kGlobals[] = {
    {"setTimeout", "f2="},
    {"setInterval", "f2="},
    {"clearTimeout", "f1p=cancel"},
    {"clearInterval", "f1p=cancel"},
    {"queueMicrotask", "f1="},
    {"console", "object{log:f0=log,info:f0=info,warn:f0=warn,error:f0=error}"},
};

}  // namespace

TEST_CASE(Prelude_AmpifySurfaceIsUnchanged) {
    Fixture f;
    auto element = f.Make("surface", kDescribeSurface);
    CHECK(element->Start());
    CHECK(f.Line("surface", "frozen ") == "true");
    for (const Expected& member : kMembers) {
        const std::string actual = f.Line("surface", std::string("member ") + member.name + " = ");
        if (actual != member.description) {
            ampify::test::ReportFailure(__FILE__, __LINE__, std::string("Ampify.") + member.name + " : " + actual);
        }
    }
    for (const Expected& global : kGlobals) {
        const std::string actual = f.Line("surface", std::string("global ") + global.name + " = ");
        if (actual != global.description) {
            ampify::test::ReportFailure(__FILE__, __LINE__, std::string(global.name) + " : " + actual);
        }
    }

    // The members above keep their order. Members added by new modules may come anywhere.
    std::string order = "," + f.Line("surface", "order ") + ",";
    size_t previous = 0;
    for (const Expected& member : kMembers) {
        size_t at = order.find(std::string(",") + member.name + ",");
        CHECK(at != std::string::npos && at >= previous);
        previous = at == std::string::npos ? previous : at;
    }
}

TEST_CASE(Prelude_DefinesEveryEntryTheKernelDispatches) {
    const std::string& prelude = ampify::api::Prelude();
    for (const char* entry : ampify::dispatch::kKernelEntries) {
        if (prelude.find("dispatch." + std::string(entry) + " =") == std::string::npos) {
            ampify::test::ReportFailure(__FILE__, __LINE__, std::string("no dispatch.") + entry + " in the prelude");
        }
    }
}

TEST_CASE(ApiModules_HaveUniqueNamesAndNatives) {
    Fixture f;
    auto element = f.Make("natives", "");
    ampify::js::Runtime runtime;
    JSContext* ctx = runtime.context();
    std::set<std::string> modules;
    std::set<std::string> natives;
    for (const ampify::api::ApiModule& module : ampify::api::Modules()) {
        CHECK(modules.insert(module.name).second);
        CHECK(module.prelude != nullptr || module.defineNatives != nullptr);
        if (!module.defineNatives) continue;
        JSValue object = JS_NewObject(ctx);
        ampify::api::NativeScope scope(ctx, object, *element);
        module.defineNatives(scope);
        JSPropertyEnum* names = nullptr;
        uint32_t count = 0;
        CHECK(JS_GetOwnPropertyNames(ctx, &names, &count, object, JS_GPN_STRING_MASK) == 0);
        for (uint32_t i = 0; i < count; i++) {
            const char* name = JS_AtomToCString(ctx, names[i].atom);
            CHECK(natives.insert(name).second);  // two modules defining the same native would overwrite each other
            JS_FreeCString(ctx, name);
        }
        JS_FreePropertyEnum(ctx, names, count);
        runtime.Free(object);
    }
    CHECK(modules.count("core") == 1 && modules.count("ui") == 1);
    CHECK(natives.count("log") == 1 && natives.count("uiTitle") == 1 && natives.count("locale") == 1);
}

TEST_CASE(Keyboard_TheWindowsHostReadsEveryKeyNameThePreludeWrites) {
    auto names = [](const char* file, const std::regex& block, const std::regex& name) {
        std::ifstream in(fs::path(AMPIFY_SOURCE_DIR) / file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        const std::string source = text.str();
        std::smatch found;
        std::set<std::string> read;
        if (!std::regex_search(source, found, block)) return read;
        const std::string body = found[1];
        for (std::sregex_iterator it(body.begin(), body.end(), name), end; it != end; ++it) read.insert((*it)[1]);
        return read;
    };
    const std::set<std::string> written = names("src/core/prelude/keyboard.cpp",
                                                std::regex(R"(KEY_NAMES = \[([^\]]*)\])"), std::regex(R"re("(\w+)")re"));
    const std::set<std::string> read = names("src/win/system/win_host.cpp", std::regex(R"(named = \{([\s\S]*?)\};)"),
                                             std::regex(R"re(\{"(\w+)", VK_)re"));
    CHECK(!written.empty() && written == read);
}

TEST_CASE(Ui_AMisspeltAttributeIsNamedOnceInTheLog) {
    Fixture f;
    auto element = f.Make("typo", R"(
        const tree = () => ({ type: "stack", children: [{ type: "button", label: "Go", onclick: 1 }] });
        Ampify.ui.panel.register("main", tree());
        Ampify.ui.panel.register("main", tree());)", R"("ui.panel")");
    CHECK(element->Start());
    const std::string line = "[typo] ui: unknown attribute, ignored: onclick on button";
    CHECK(f.Logged(line));
    CHECK(f.out.str().find(line) == f.out.str().rfind(line));
}

TEST_CASE(Element_DeliverEventCallsTheNamedDispatchEntry) {
    Fixture f;
    auto element = f.Make("events", R"(Ampify.keyboard.bind("ctrl+alt+right", () => Ampify.log("next"));)",
                          R"("ui.keyboard")");
    CHECK(element->Start());
    element->DeliverEvent("key", "Ctrl+Alt+Right");
    element->Pump();
    CHECK(f.Logged("[events] next"));

    // An entry that no module defines is logged and does not stop the element.
    element->DeliverEvent("absent", "{}");
    element->Pump();
    CHECK(element->running());
    element->Stop();
}

namespace {
struct CounterState {
    int value = 0;
};
struct OtherState {
    int value = 0;
};
}  // namespace

TEST_CASE(Element_ModuleStateIsPerTypeAndDroppedWithTheRuntime) {
    Fixture f;
    auto element = f.Make("state", "");
    ampify::ScriptBridge::State<CounterState>(element.get()).value = 3;
    CHECK(ampify::ScriptBridge::State<CounterState>(element.get()).value == 3);
    CHECK(ampify::ScriptBridge::State<OtherState>(element.get()).value == 0);
    CHECK(element->Start());
    CHECK(ampify::ScriptBridge::State<CounterState>(element.get()).value == 3);
    element->Stop();
    CHECK(ampify::ScriptBridge::State<CounterState>(element.get()).value == 0);
}

namespace {

// Capabilities as a module would declare them in its own header.
struct EchoHost {
    static constexpr std::string_view kCapabilityName = "test.echo";
    virtual ~EchoHost() = default;
    virtual std::string Echo(const std::string& text) = 0;
};

struct ChimeHost {
    static constexpr std::string_view kCapabilityName = "test.chime";
    virtual ~ChimeHost() = default;
    virtual int Chimes() = 0;
};

// A host that offers EchoHost only. FakeHost comes first, so EchoHost sits at another address in the object.
struct EchoingHost : ampify::test::FakeHost, EchoHost {
    std::string Echo(const std::string& text) override { return "echo " + text; }
    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<EchoHost>(name, this)) return found;
        return FakeHost::QueryCapability(name);
    }
};

}  // namespace

TEST_CASE(Host_CapabilityIsNullUnlessTheHostOffersIt) {
    ampify::test::FakeHost plain;
    ampify::Host& plainHost = plain;
    CHECK(plainHost.Capability<EchoHost>() == nullptr);

    EchoingHost echoing;
    ampify::Host& host = echoing;
    EchoHost* echo = host.Capability<EchoHost>();
    CHECK(echo != nullptr);
    CHECK(echo == static_cast<EchoHost*>(&echoing));
    if (echo) CHECK(echo->Echo("hello") == "echo hello");
    CHECK(host.Capability<ChimeHost>() == nullptr);
}

namespace {

// Keeps each command until the test answers it, as the real runner answers from its own thread.
struct FakeKit : ampify::KitCommandHost {
    std::vector<std::vector<std::string>> runs;
    std::string lastOwner;
    Done pending;

    void RunKitCommand(const std::string& owner, const std::vector<std::string>& arguments, Done done) override {
        lastOwner = owner;
        runs.push_back(arguments);
        pending = std::move(done);
    }
    void Forget(const std::string&) override { pending = nullptr; }
};

}  // namespace

TEST_CASE(KitModule_OnlyTheMarketplaceRunsTheKitCommands) {
    Fixture f;
    FakeKit kit;
    f.host.kit = &kit;

    auto market = f.Make("marketplace", R"JS(
        Ampify.kit.run(["install", "glass"]).then((r) => Ampify.log("done " + r.code + " " + r.out));
        Ampify.kit.run(["update"]).catch((e) => Ampify.log("refused " + e.name));
        Ampify.kit.run(["list", "--kit-dir", "C:/other"]).catch((e) => Ampify.log("folder " + e.name));
    )JS", "\"kit.manage\"");
    CHECK(market->Start());
    CHECK(ampify::test::PumpUntil(*market, [&] { return f.Logged("[marketplace] folder "); }));
    CHECK(f.Logged("[marketplace] refused PermissionDenied"));
    CHECK(f.Logged("[marketplace] folder PermissionDenied"));
    CHECK(kit.runs.size() == 1);
    CHECK(kit.runs.size() == 1 && kit.runs[0] == std::vector<std::string>({"install", "glass"}));
    CHECK(kit.lastOwner == "marketplace");

    kit.pending(0, "installed", "");
    CHECK(ampify::test::PumpUntil(*market, [&] { return f.Logged("[marketplace] done 0 installed"); }));

    // Another element with the same permission is refused: the Marketplace is the only one the kit trusts.
    auto intruder = f.Make("kit-intruder", R"JS(
        Ampify.kit.run(["list"]).catch((e) => Ampify.log("intruder " + e.name));
    )JS", "\"kit.manage\"");
    CHECK(intruder->Start());
    CHECK(ampify::test::PumpUntil(*intruder, [&] { return f.Logged("[kit-intruder] intruder "); }));
    CHECK(f.Logged("[kit-intruder] intruder PermissionDenied"));
    CHECK(kit.runs.size() == 1);

    auto none = f.Make("kit-none", R"JS(
        Ampify.kit.run(["list"]).catch((e) => Ampify.log("none " + e.name));
    )JS", "");
    CHECK(none->Start());
    CHECK(ampify::test::PumpUntil(*none, [&] { return f.Logged("[kit-none] none "); }));
    CHECK(f.Logged("[kit-none] none PermissionDenied"));

    // Without the runner (a process with no kit), the page is told so instead of waiting forever.
    market->Stop();
    f.host.kit = nullptr;
    auto bare = f.Make("marketplace", R"JS(
        Ampify.kit.run(["list"]).then((r) => Ampify.log("bare " + r.code + " " + r.err));
    )JS", "\"kit.manage\"");
    CHECK(bare->Start());
    CHECK(ampify::test::PumpUntil(*bare, [&] { return f.Logged("[marketplace] bare "); }));
    CHECK(f.Logged("[marketplace] bare -1 Ampify commands are not available in this process"));

    intruder->Stop();
    none->Stop();
    bare->Stop();
}
