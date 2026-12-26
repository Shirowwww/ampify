#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/core/base/i18n.hpp"
#include "../../src/core/base/journal.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../../src/core/extensions/script_extension.hpp"
#include "../fake_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;

// An element with its own folder, a fake host, and a log in a string.
struct Fixture : ampify::test::ElementFixture<> {
    std::unique_ptr<ampify::ScriptExtension> Make(const std::string& id, const std::string& kind,
                                               const std::string& permissions, const std::string& main) {
        return ElementFixture<>::Make({.id = id, .kind = kind, .permissions = permissions}, main);
    }
};

}  // namespace

TEST_CASE(Interface_ATopbarButtonIsRecordedAndItsClickRuns) {
    Fixture f;
    auto element = f.Make("button", "extension", R"("ui.topbar")",
                          R"(Ampify.ui.topbar.addButton({ label: "Paroles", icon: "<svg/>", onClick: () => Ampify.log("clic") });)");
    CHECK(element->Start());
    auto controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    CHECK(controls[0].elementId == "button");
    CHECK(controls[0].placement == "topbar");
    CHECK(controls[0].label == "Paroles");

    element->DeliverClick(controls[0].id);
    element->Pump();
    CHECK(f.Logged("[button] clic"));
    element->Stop();
}

TEST_CASE(Interface_APlaybarTextWithoutOnClickIsNotClickable) {
    Fixture f;
    auto element = f.Make("volume", "extension", R"("ui.playbar", "ui.sidebar")",
                          R"(Ampify.ui.playbar.addButton({ label: "50 %" });
                             try { Ampify.ui.sidebar.addItem({ label: "Stats" }); } catch (e) { Ampify.log("refused"); })");
    CHECK(element->Start());
    auto controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    CHECK(controls.size() == 1 && controls[0].label == "50 %" && !controls[0].clickable);
    CHECK(f.Logged("refused"));  // a sidebar entry is there to be clicked
    element->Stop();
}

TEST_CASE(Interface_APlaybarTextGoesBesideTheVolume) {
    Fixture f;
    auto element = f.Make("beside", "extension", R"("ui.playbar")",
                          R"(Ampify.ui.playbar.addButton({ label: "50 %", beside: "volume" });
                             try { Ampify.ui.playbar.addButton({ label: "x", beside: "airplay" }); }
                             catch (e) { Ampify.log("refused " + e.message); })");
    CHECK(element->Start());
    auto controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);  // the refused one is taken out again
    CHECK(controls.size() == 1 && controls[0].beside == "volume");
    CHECK(f.Logged("refused ui: beside expects"));
    element->Stop();
}

TEST_CASE(Interface_APlaybarButtonAsksForTheFullScreenPlayer) {
    Fixture f;
    auto element = f.Make("player", "extension", R"("ui.playbar", "ui.topbar")",
                          R"(Ampify.ui.playbar.addButton({ label: "Sing", onClick: () => {}, player: true });
                             Ampify.ui.playbar.addButton({ label: "Panel", onClick: () => {} });
                             Ampify.ui.topbar.addButton({ label: "Top", onClick: () => {}, player: true });)");
    CHECK(element->Start());
    auto controls = f.host.ui.Controls();
    CHECK(controls.size() == 3);
    CHECK(controls.size() == 3 && controls[0].player && !controls[1].player);
    CHECK(controls.size() == 3 && !controls[2].player);  // the top bar has no place in the player
    element->Stop();
}

TEST_CASE(Interface_AButtonNeedsItsPermission) {
    Fixture f;
    auto element = f.Make("nobar", "extension", "", R"(Ampify.ui.playbar.addButton({ onClick: () => {} });)");
    CHECK(!element->Start());
    CHECK(f.host.ui.Controls().empty());
    CHECK(f.Logged("ui.playbar"));
}

TEST_CASE(Interface_AnUnknownMenuKindIsRefused) {
    Fixture f;
    auto element = f.Make("menus", "extension", R"("ui.menu")",
                          R"(Ampify.ui.menu.addItem("sidebar", { onClick: () => {} });)");
    CHECK(!element->Start());
    CHECK(f.host.ui.Controls().empty());
}

TEST_CASE(Interface_ASubmenuHoldsItsEntriesAndEachOneClicks) {
    Fixture f;
    auto element = f.Make("submenu", "extension", R"("ui.menu")", R"(
        Ampify.ui.menu.addItem("context", { label: "Tools", items: [
          { label: "Copy title", onClick: (item) => Ampify.log("copy " + item.title) },
          { label: "Search", onClick: (item) => Ampify.log("search " + item.title) },
        ] });
        Ampify.ui.menu.addItem("context", { label: "Alone", onClick: () => Ampify.log("alone") });)");
    CHECK(element->Start());
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 4);
    if (controls.size() != 4) return;
    CHECK(!controls[0].clickable && controls[0].parent == 0 && controls[0].label == "Tools");
    CHECK(controls[1].clickable && controls[1].parent == controls[0].id);
    CHECK(controls[2].clickable && controls[2].parent == controls[0].id);
    CHECK(controls[3].clickable && controls[3].parent == 0);
    element->DeliverEvent("menuClick", R"({"id":)" + std::to_string(controls[2].id) + R"(,"title":"Merci"})");
    element->DeliverEvent("menuClick", R"({"id":)" + std::to_string(controls[1].id) + R"(,"title":"Merci"})");
    element->Pump();
    CHECK(f.Logged("[submenu] search Merci"));
    CHECK(f.Logged("[submenu] copy Merci"));
    element->Stop();
    CHECK(f.host.ui.Controls().empty());
}

TEST_CASE(Interface_AContextEntryGetsTheKindAndIdentifiersOfItsItem) {
    Fixture f;
    auto element = f.Make("items", "extension", R"("ui.menu")", R"(
        Ampify.ui.menu.addItem("context", { label: "Show", onClick: (detail) => Ampify.log(JSON.stringify(detail)) });)");
    CHECK(element->Start());
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    if (controls.size() != 1) return;
    const std::string id = std::to_string(controls[0].id);
    element->DeliverEvent("menuClick", R"({"id":)" + id + R"(,"title":"Merci","item":{"kind":"album","id":"12","canonicalId":"c"}})");
    element->DeliverEvent("menuClick", R"({"id":)" + id + R"(,"title":"Merci","item":{"kind":"song"}})");
    element->DeliverEvent("menuClick", R"({"id":)" + id + R"(,"title":"Merci"})");
    element->DeliverEvent("menuClick", R"({"id":)" + id + R"(,"title":"Merci","item":"not an object"})");
    element->Pump();
    CHECK(f.Logged(R"([items] {"title":"Merci","item":{"kind":"album","id":"12","canonicalId":"c"}})"));
    CHECK(f.Logged(R"([items] {"title":"Merci","item":{"kind":"song"}})"));
    CHECK(f.Logged(R"([items] {"title":"Merci"})"));
    element->Stop();
}

TEST_CASE(Interface_ASubmenuIsRefusedEmptyTooLongOrNested) {
    Fixture f;
    auto element = f.Make("badsubmenu", "extension", R"("ui.menu")", R"(
        const tries = [
          { label: "Empty", items: [] },
          { label: "Nested", items: [{ label: "Inner", items: [{ label: "x", onClick: () => {} }] }] },
          { label: "Many", items: Array.from({ length: 21 }, () => ({ label: "x", onClick: () => {} })) },
          { label: "Text", items: "not a list" },
        ];
        for (const options of tries) {
          try { Ampify.ui.menu.addItem("context", options); Ampify.log("accepted " + options.label); }
          catch (e) { Ampify.log("refused " + options.label + " " + e.name); }
        })");
    CHECK(element->Start());
    CHECK(f.Logged("refused Empty TypeError"));
    CHECK(f.Logged("refused Nested TypeError"));
    CHECK(f.Logged("refused Many TypeError"));
    CHECK(f.Logged("refused Text TypeError"));
    CHECK(!f.Logged("accepted"));
}

TEST_CASE(Interface_ASidebarEntryCanStartOnAndBeSwitched) {
    Fixture f;
    auto element = f.Make("sideon", "extension", R"("ui.sidebar")", R"(
        const id = Ampify.ui.sidebar.addItem({ label: "Stats", icon: "", onClick: () => {}, active: true });
        Ampify.log("id " + typeof id);
        Ampify.ui.setActive(id, false);
        Ampify.ui.setActive(id, true);)");
    CHECK(element->Start());
    CHECK(f.Logged("id number"));
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    if (controls.size() != 1) return;
    CHECK(controls[0].placement == "sidebar" && controls[0].active);
}

TEST_CASE(Interface_ASubmenuWithABadEntryLeavesNothingInTheModel) {
    Fixture f;
    auto element = f.Make("halfsubmenu", "extension", R"("ui.menu")", R"(
        try {
          Ampify.ui.menu.addItem("context", { label: "Half", items: [
            { label: "good", onClick: () => {} },
            { label: "no click" },
          ] });
          Ampify.log("accepted");
        } catch (e) { Ampify.log("refused " + e.name); })");
    CHECK(element->Start());
    CHECK(f.Logged("refused TypeError"));
    CHECK(f.host.ui.Controls().empty());
}

TEST_CASE(Interface_AnEntryCannotJoinTheSubmenuOfAnotherElementOrMenu) {
    ampify::UiModel model;
    int tools = model.AddControl("one", "menu-context", "Tools", "", false, 0);
    CHECK(tools != 0);
    CHECK(model.AddControl("one", "menu-context", "Inside", "", true, tools) != 0);
    CHECK(model.AddControl("two", "menu-context", "Foreign", "", true, tools) == 0);  // another element's
    CHECK(model.AddControl("one", "menu-app", "Other menu", "", true, tools) == 0);   // another menu
    CHECK(model.AddControl("one", "menu-context", "Ghost", "", true, 999) == 0);      // no such submenu
    CHECK(model.AddControl("one", "menu-context", "Text", "", false, tools) == 0);    // an entry must be clickable
    int inner = model.AddControl("one", "menu-context", "Entry", "", true, tools);
    CHECK(model.AddControl("one", "menu-context", "Deeper", "", true, inner) == 0);   // not a submenu itself
}

TEST_CASE(Interface_AButtonStartsOnAndSetActiveSwitchesItOnAndOff) {
    Fixture f;
    auto element = f.Make("toggle-button", "extension", R"("ui.playbar", "ui.topbar")", R"(
        const a = Ampify.ui.playbar.addButton({ label: "A", active: true, onClick: () => {} });
        const b = Ampify.ui.topbar.addButton({ label: "B", onClick: () => {} });
        Ampify.log("start " + a + " " + b);
        Ampify.log("on " + Ampify.ui.setActive(b, true));
        Ampify.log("off " + Ampify.ui.setActive(a, false));
        Ampify.log("unknown " + Ampify.ui.setActive(999, true));)");
    CHECK(element->Start());
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 2);
    if (controls.size() != 2) return;
    CHECK(!controls[0].active);  // a: started on, then switched off
    CHECK(controls[1].active);   // b: started off, then switched on
    CHECK(f.Logged("[toggle-button] on true"));
    CHECK(f.Logged("[toggle-button] off true"));
    CHECK(f.Logged("[toggle-button] unknown false"));
    element->Stop();
}

TEST_CASE(Interface_AnElementCannotSwitchAnotherElementsButton) {
    ampify::UiModel model;
    int mine = model.AddControl("one", "playbar", "A", "", true, 0);
    CHECK(!model.SetControlActive("two", mine, true));
    CHECK(model.SetControlActive("one", mine, true));
    bool active = false;
    for (const ampify::UiControl& control : model.Controls()) {
        if (control.id == mine) active = control.active;
    }
    CHECK(active);
}

TEST_CASE(Interface_APlaybarButtonMarksAStretchOfTheProgressLine) {
    Fixture f;
    auto element = f.Make("marker", "extension", R"("ui.playbar")", R"(
        const id = Ampify.ui.playbar.addButton({ label: "Loop", onClick: () => {} });
        Ampify.log("both " + Ampify.ui.playbar.mark(id, 0.75, 0.25));
        Ampify.log("unknown " + Ampify.ui.playbar.mark(999, 0.1));
        try { Ampify.ui.playbar.mark(id, "half"); } catch (e) { Ampify.log("text " + e.name); })");
    CHECK(element->Start());
    CHECK(f.Logged("[marker] both true"));
    CHECK(f.Logged("[marker] unknown false"));
    CHECK(f.Logged("[marker] text TypeError"));
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    if (controls.size() != 1) return;
    CHECK_NEAR(controls[0].markFrom, 0.25, 1e-9);  // marked backwards: the two ends swap
    CHECK_NEAR(controls[0].markTo, 0.75, 1e-9);
    element->Stop();
}

TEST_CASE(Interface_AMarkKeepsToTheLineAndClearsWithoutAStart) {
    ampify::UiModel model;
    int loop = model.AddControl("one", "playbar", "Loop", "", true, 0);
    int top = model.AddControl("one", "topbar", "Top", "", true, 0);
    auto markOf = [&model, loop]() {
        for (const ampify::UiControl& control : model.Controls()) {
            if (control.id == loop) return std::make_pair(control.markFrom, control.markTo);
        }
        return std::make_pair(-2.0, -2.0);
    };
    CHECK(!model.SetControlMark("two", loop, 0.5, -1));  // another element's button
    CHECK(!model.SetControlMark("one", top, 0.5, -1));   // only the play bar has a progress line
    CHECK(model.SetControlMark("one", loop, 0.2, 1.5));
    CHECK(markOf() == std::make_pair(0.2, 1.0));
    CHECK(model.SetControlMark("one", loop, 1.5, -1));  // a start alone: the end is not marked yet
    CHECK(markOf() == std::make_pair(1.0, -1.0));
    CHECK(model.SetControlMark("one", loop, -1, -1));
    CHECK(markOf() == std::make_pair(-1.0, -1.0));
}

TEST_CASE(Interface_APlaybarMarkClearsWhenCalledWithoutAStart) {
    Fixture f;
    auto element = f.Make("unmark", "extension", R"("ui.playbar")", R"(
        const id = Ampify.ui.playbar.addButton({ label: "Loop", onClick: () => {} });
        Ampify.ui.playbar.mark(id, 0.2);
        Ampify.log("cleared " + Ampify.ui.playbar.mark(id));)");
    CHECK(element->Start());
    CHECK(f.Logged("[unmark] cleared true"));
    std::vector<ampify::UiControl> controls = f.host.ui.Controls();
    CHECK(controls.size() == 1);
    if (controls.size() != 1) return;
    CHECK(controls[0].markFrom < 0 && controls[0].markTo < 0);
    element->Stop();
}

TEST_CASE(Interface_TheLastElementToAskForAReadoutIsTheOneShown) {
    ampify::UiModel model;
    std::uint64_t serial = model.PlaybarHover().serial;
    model.SetPlaybarReadout("one", 180000);
    model.SetPlaybarReadout("two", 240000);
    CHECK_NEAR(model.PlaybarHover().totalMs, 240000, 1e-9);
    CHECK(model.PlaybarHover().serial != serial);
    model.SetPlaybarReadout("two", 0);  // takes its readout away: the first one shows again
    CHECK_NEAR(model.PlaybarHover().totalMs, 180000, 1e-9);
    model.SetPlaybarReadout("one", std::nan(""));
    CHECK_NEAR(model.PlaybarHover().totalMs, 0, 1e-9);
}

TEST_CASE(Interface_AStoppedElementTakesItsReadoutAndItsListeningAway) {
    ampify::UiModel model;
    model.SetPlaybarReadout("one", 180000);
    model.SetPlaybarHoverListener("one", true);
    model.SetPlaybarHoverListener("one", true);  // once only
    CHECK(model.PlaybarHover().listeners == std::vector<std::string>{"one"});
    std::uint64_t serial = model.PlaybarHover().serial;
    model.RemoveElement("one");
    CHECK_NEAR(model.PlaybarHover().totalMs, 0, 1e-9);
    CHECK(model.PlaybarHover().listeners.empty());
    CHECK(model.PlaybarHover().serial != serial);
}

TEST_CASE(Interface_AReadoutAndOnHoverNeedThePlaybarPermission) {
    Fixture f;
    auto element = f.Make("noreadout", "extension", R"("player.read")", R"(
        try { Ampify.ui.playbar.readout(1000); } catch (e) { Ampify.log("readout " + e.name); }
        try { Ampify.ui.playbar.onHover(() => {}); } catch (e) { Ampify.log("hover " + e.name); })");
    CHECK(element->Start());
    CHECK(f.Logged("[noreadout] readout PermissionDenied"));
    CHECK(f.Logged("[noreadout] hover PermissionDenied"));
    element->Stop();
}

TEST_CASE(Interface_OnHoverHearsWherePointerIsAndNullWhenItLeaves) {
    Fixture f;
    auto element = f.Make("hover", "extension", R"("ui.playbar")", R"(
        Ampify.ui.playbar.readout(200000);
        try { Ampify.ui.playbar.readout("long"); } catch (e) { Ampify.log("text " + e.name); }
        const stop = Ampify.ui.playbar.onHover((part) => Ampify.log("part " + part));
        Ampify.ui.playbar.onHover((part) => { if (part === null) stop(); });)");
    CHECK(element->Start());
    CHECK(f.Logged("[hover] text TypeError"));
    CHECK_NEAR(f.host.ui.PlaybarHover().totalMs, 200000, 1e-9);
    CHECK(f.host.ui.PlaybarHover().listeners == std::vector<std::string>{"hover"});
    element->DeliverEvent("playbarHover", R"({"part":0.25})");
    element->DeliverEvent("playbarHover", R"({"part":1.5})");
    element->DeliverEvent("playbarHover", R"({"part":null})");
    element->Pump();
    CHECK(f.Logged("[hover] part 0.25"));
    CHECK(f.Logged("[hover] part 1"));  // kept on the line
    CHECK(f.Logged("[hover] part null"));
    CHECK(f.host.ui.PlaybarHover().listeners == std::vector<std::string>{"hover"});  // one listener is left
    element->Stop();
    CHECK(f.host.ui.PlaybarHover().listeners.empty());
}

TEST_CASE(Interface_TheLastElementToNameTheAudioBadgeIsTheOneShown) {
    ampify::UiModel model;
    std::uint64_t serial = model.AudioBadge().serial;
    model.SetAudioBadge("one", "Hi-Res", "<svg/>");
    model.SetAudioBadge("two", "Studio", "");
    CHECK(model.AudioBadge().elementId == "two");
    CHECK(model.AudioBadge().label == "Studio");
    CHECK(model.AudioBadge().serial != serial);
    model.SetAudioBadge("two", "", "");  // gives the badge back: the first one shows again
    CHECK(model.AudioBadge().label == "Hi-Res");
    CHECK(model.AudioBadge().icon == "<svg/>");
    serial = model.AudioBadge().serial;
    model.RemoveElement("one");
    CHECK(model.AudioBadge().elementId.empty());
    CHECK(model.AudioBadge().serial != serial);
}

TEST_CASE(Interface_TheAudioBadgeNeedsThePlaybarPermissionAndALabel) {
    Fixture f;
    auto denied = f.Make("nobadge", "extension", R"("player.read")", R"(
        try { Ampify.ui.playbar.audioBadge({ label: "Hi-Res" }); } catch (e) { Ampify.log("badge " + e.name); })");
    CHECK(denied->Start());
    CHECK(f.Logged("[nobadge] badge PermissionDenied"));
    denied->Stop();

    auto element = f.Make("badge", "extension", R"("ui.playbar")", R"(
        try { Ampify.ui.playbar.audioBadge({ icon: "<svg/>" }); } catch (e) { Ampify.log("nolabel " + e.name); }
        try { Ampify.ui.playbar.audioBadge("Hi-Res"); } catch (e) { Ampify.log("text " + e.name); }
        Ampify.ui.playbar.audioBadge({ label: "Hi-Res Lossless", icon: "<svg/>" });)");
    CHECK(element->Start());
    CHECK(f.Logged("[badge] nolabel TypeError"));
    CHECK(f.Logged("[badge] text TypeError"));
    CHECK(f.host.ui.AudioBadge().label == "Hi-Res Lossless");
    CHECK(f.host.ui.AudioBadge().icon == "<svg/>");
    element->Stop();
    CHECK(f.host.ui.AudioBadge().elementId.empty());
}

TEST_CASE(Interface_ABadTreeIsRefusedWhenItIsRegistered) {
    Fixture f;
    auto element = f.Make("badpanel", "extension", R"("ui.panel")",
                          R"(Ampify.ui.panel.register("bar", { type: "script", text: "x" });)");
    CHECK(!element->Start());
    CHECK(!f.host.ui.Panel("badpanel", "bar").has_value());
}

TEST_CASE(Interface_APanelIsStoredUnderItsName) {
    Fixture f;
    auto element = f.Make("panel", "extension", R"("ui.panel")",
                          R"(Ampify.ui.panel.register("lyrics-bar", { type: "stack", children: [{ type: "text", text: "Paroles" }] });)");
    CHECK(element->Start());
    auto panel = f.host.ui.Panel("panel", "lyrics-bar");
    CHECK(panel.has_value());
    CHECK(panel->tree.Find("type")->AsString() != nullptr);
    element->Stop();
}

TEST_CASE(Interface_PanelNamesAreLowercaseAndSimple) {
    Fixture f;
    auto element = f.Make("names", "extension", R"("ui.panel")",
                          R"(Ampify.ui.panel.register("../secret", { type: "text" });)");
    CHECK(!element->Start());
    CHECK(f.host.ui.Controls().empty());
}

TEST_CASE(Interface_PagesAreForAppsOnly) {
    Fixture f;
    auto extension = f.Make("pages-ext", "extension", R"("ui.page")",
                            R"(Ampify.ui.page.register("/home", { type: "text" });)");
    CHECK(!extension->Start());

    auto app = f.Make("pages-app", "app", R"("ui.page")",
                      R"(Ampify.ui.page.register("/home", { type: "text", text: "Accueil" });)");
    CHECK(app->Start());
    CHECK(f.host.ui.Page("pages-app", "/home").has_value());
    app->Stop();
}

TEST_CASE(Interface_NavigateAsksForAPage) {
    Fixture f;
    auto element = f.Make("nav", "extension", R"("ui.page")", R"(Ampify.ui.navigate("/library");)");
    CHECK(element->Start());
    auto route = f.host.ui.Route();
    CHECK(route.has_value());
    CHECK(route->first == "nav");
    CHECK(route->second == "/library");
}

TEST_CASE(Interface_ApplePlayerNeedsTheFullscreenPermission) {
    Fixture f;
    auto denied = f.Make("apple-no", "extension", "", R"(Ampify.ui.applePlayer.open();)");
    CHECK(!denied->Start());
    CHECK(f.host.ui.ApplePlayerRequests() == 0);

    auto allowed = f.Make("apple-yes", "extension", R"("ui.fullscreen")",
                          R"(Ampify.ui.applePlayer.open(); Ampify.ui.applePlayer.open();)");
    CHECK(allowed->Start());
    CHECK(f.host.ui.ApplePlayerRequests() == 2);
}

TEST_CASE(Interface_TheMiniPlayerOpensClosesAndTogglesWithTheFullscreenPermission) {
    Fixture f;
    auto denied = f.Make("mini-no", "extension", "", R"(Ampify.ui.miniPlayer.toggle();)");
    CHECK(!denied->Start());
    CHECK(f.host.ui.MiniPlayerRequest().first == 0);

    auto opened = f.Make("mini-open", "extension", R"("ui.fullscreen")", R"(Ampify.ui.miniPlayer.open();)");
    CHECK(opened->Start());
    CHECK(f.host.ui.MiniPlayerRequest().first == 1);
    CHECK(f.host.ui.MiniPlayerRequest().second == ampify::MiniPlayerAction::Open);

    auto closed = f.Make("mini-close", "extension", R"("ui.fullscreen")",
                         R"(Ampify.ui.miniPlayer.toggle(); Ampify.ui.miniPlayer.close();)");
    CHECK(closed->Start());
    CHECK(f.host.ui.MiniPlayerRequest().first == 3);
    CHECK(f.host.ui.MiniPlayerRequest().second == ampify::MiniPlayerAction::Close);
}

TEST_CASE(Interface_GoToAsksForTheAlbumArtistOrRowOfTheSongPlayingWithThePlayerReadPermission) {
    Fixture f;
    auto denied = f.Make("goto-no", "extension", "", R"(Ampify.ui.goTo("album");)");
    CHECK(!denied->Start());
    CHECK(f.host.ui.GoToRequest().first == 0);

    auto album = f.Make("goto-album", "extension", R"("player.read")",
                        R"(if (Ampify.ui.goTo("album") !== true) throw new Error("not asked");)");
    CHECK(album->Start());
    CHECK(f.host.ui.GoToRequest().first == 1);
    CHECK(f.host.ui.GoToRequest().second == ampify::GoToTarget::Album);

    auto both = f.Make("goto-both", "extension", R"("player.read")",
                       R"(Ampify.ui.goTo("artist"); Ampify.ui.goTo("song");)");
    CHECK(both->Start());
    CHECK(f.host.ui.GoToRequest().first == 3);
    CHECK(f.host.ui.GoToRequest().second == ampify::GoToTarget::Song);

    auto wrong = f.Make("goto-wrong", "extension", R"("player.read")", R"(
        let refused = false;
        try { Ampify.ui.goTo("playlist"); } catch (e) { refused = e.name === "RangeError"; }
        if (!refused) throw new Error("an unknown target went through");)");
    CHECK(wrong->Start());
    CHECK(f.host.ui.GoToRequest().first == 3);
}

namespace {
const std::string kMotion = "https://mvod.itunes.apple.com/itunes-assets/HLSMusic122/v4/be/42/f8/P517392561_sdr_360x360_-.mp4";
}

TEST_CASE(Interface_TheMiniPlayerWindowTakesTheLastElementsWishesWithinBounds) {
    ampify::UiModel model;
    std::uint64_t serial = model.MiniPlayer().serial;
    model.SetMiniPlayer("one", 0.8, true, "");
    model.SetMiniPlayer("two", 0.1, false, kMotion);  // below the floor: the window stays findable
    CHECK(model.MiniPlayer().elementId == "two");
    CHECK(model.MiniPlayer().opacity == ampify::kMiniOpacityMin);
    CHECK(model.MiniPlayer().motion == kMotion);
    CHECK(!model.MiniPlayer().favorite);
    CHECK(model.MiniPlayer().serial != serial);
    model.SetMiniPlayer("two", 1, false, "");  // asks nothing: the first element's wishes show again
    CHECK(model.MiniPlayer().elementId == "one");
    CHECK(model.MiniPlayer().opacity == 0.8);
    CHECK(model.MiniPlayer().favorite);
    model.SetMiniPlayer("one", std::nan(""), true, "https://example.com/a.mp4");  // not Apple's: no video
    CHECK(model.MiniPlayer().opacity == 1.0);
    CHECK(model.MiniPlayer().motion.empty());
    serial = model.MiniPlayer().serial;
    model.RemoveElement("one");
    CHECK(model.MiniPlayer().elementId.empty());
    CHECK(model.MiniPlayer().opacity == 1.0);
    CHECK(model.MiniPlayer().serial != serial);
}

TEST_CASE(Interface_OnlyApplesMotionArtworkFilesAreAnimatedCovers) {
    CHECK(ampify::IsMotionArtworkAddress(kMotion));
    CHECK(!ampify::IsMotionArtworkAddress("http://mvod.itunes.apple.com/a.mp4"));            // not https
    CHECK(!ampify::IsMotionArtworkAddress("https://mvod.itunes.apple.com.evil.com/a.mp4"));  // another host
    CHECK(!ampify::IsMotionArtworkAddress("https://mvod.itunes.apple.com/a.m3u8"));          // not the file
    CHECK(!ampify::IsMotionArtworkAddress("https://mvod.itunes.apple.com/a b.mp4"));
    CHECK(!ampify::IsMotionArtworkAddress("https://mvod.itunes.apple.com/" + std::string(1100, 'a') + ".mp4"));
}

TEST_CASE(Interface_TheMiniPlayerSetChecksItsOptions) {
    Fixture f;
    auto element = f.Make("mini-set", "extension", R"("ui.fullscreen")", R"(
        Ampify.ui.miniPlayer.set({ opacity: 0.75, favorite: true, motion: ")" + kMotion + R"(" });
        try { Ampify.ui.miniPlayer.set({ opacity: "half" }); } catch (e) { Ampify.log("[set] " + e.name); }
        try { Ampify.ui.miniPlayer.set(3); } catch (e) { Ampify.log("[set] " + e.name); }
        try { Ampify.ui.miniPlayer.set({ motion: "https://example.com/v.mp4" }); } catch (e) { Ampify.log("[set] " + e.name); }
    )");
    CHECK(element->Start());
    CHECK(f.host.ui.MiniPlayer().elementId == "mini-set");
    CHECK(f.host.ui.MiniPlayer().opacity == 0.75);
    CHECK(f.host.ui.MiniPlayer().favorite);
    CHECK(f.host.ui.MiniPlayer().motion == kMotion);
    CHECK(f.Logged("[set] TypeError"));
    CHECK(f.Logged("[set] RangeError"));
    element->Stop();
    CHECK(f.host.ui.MiniPlayer().elementId.empty());
}

TEST_CASE(Interface_TheAnimatedCoverTakesTheLastElementsVideoAndItsPlaces) {
    ampify::UiModel model;
    std::uint64_t serial = model.AnimatedCover().serial;
    model.SetAnimatedCover("one", kMotion, {.playbar = true});
    model.SetAnimatedCover("two", kMotion, {.fullscreen = true, .mini = true});
    CHECK(model.AnimatedCover().elementId == "two");
    CHECK(model.AnimatedCover().video == kMotion);
    CHECK(!model.AnimatedCover().places.playbar);
    CHECK(model.AnimatedCover().places.fullscreen);
    CHECK(model.AnimatedCover().places.mini);
    CHECK(model.AnimatedCover().serial != serial);
    model.SetAnimatedCover("two", "", {.fullscreen = true});  // no video: the first element's shows again
    CHECK(model.AnimatedCover().elementId == "one");
    CHECK(model.AnimatedCover().places.playbar);
    model.SetAnimatedCover("one", "https://example.com/a.mp4", {.playbar = true});  // not Apple's: nothing
    CHECK(model.AnimatedCover().elementId.empty());
    model.SetAnimatedCover("one", kMotion, {});  // nowhere to play: nothing either
    CHECK(model.AnimatedCover().elementId.empty());
    model.SetAnimatedCover("one", kMotion, {.panel = true});  // Ampify's own panels alone are a place too
    CHECK(model.AnimatedCover().places.panel);
    CHECK(!model.AnimatedCover().always);
    model.SetAnimatedCover("one", kMotion, {.panel = true}, true);  // with Windows' animation effects off too
    CHECK(model.AnimatedCover().always);
    model.SetAnimatedCover("one", kMotion, {.mini = true});
    serial = model.AnimatedCover().serial;
    model.RemoveElement("one");
    CHECK(model.AnimatedCover().elementId.empty());
    CHECK(model.AnimatedCover().video.empty());
    CHECK(model.AnimatedCover().serial != serial);
}

TEST_CASE(Interface_TheAnimatedCoverSetChecksItsOptionsAndPermissions) {
    Fixture f;
    auto element = f.Make("cover-set", "extension", R"("ui.playbar", "ui.fullscreen")", R"(
        Ampify.ui.animatedCover.set({ video: ")" + kMotion + R"(", playbar: true, fullscreen: true });
        try { Ampify.ui.animatedCover.set({ video: 3 }); } catch (e) { Ampify.log("[set] " + e.name); }
        try { Ampify.ui.animatedCover.set("x"); } catch (e) { Ampify.log("[set] " + e.name); }
        try { Ampify.ui.animatedCover.set({ video: "https://example.com/v.mp4", playbar: true }); } catch (e) { Ampify.log("[set] " + e.name); }
    )");
    CHECK(element->Start());
    CHECK(f.host.ui.AnimatedCover().elementId == "cover-set");
    CHECK(f.host.ui.AnimatedCover().places.playbar);
    CHECK(f.host.ui.AnimatedCover().places.fullscreen);
    CHECK(!f.host.ui.AnimatedCover().places.mini);
    CHECK(!f.host.ui.AnimatedCover().always);
    CHECK(f.Logged("[set] TypeError"));
    CHECK(f.Logged("[set] RangeError"));
    element->Stop();
    CHECK(f.host.ui.AnimatedCover().elementId.empty());

    // The play bar asks for ui.playbar, Apple's players for ui.fullscreen.
    auto barOnly = f.Make("cover-bar", "extension", R"("ui.playbar")", R"(
        Ampify.ui.animatedCover.set({ video: ")" + kMotion + R"(", playbar: true, panel: true, always: true });
        try { Ampify.ui.animatedCover.set({ video: ")" + kMotion + R"(", mini: true }); } catch (e) { Ampify.log("[perm] " + e.message); }
    )");
    CHECK(barOnly->Start());
    CHECK(f.host.ui.AnimatedCover().places.playbar);
    CHECK(f.host.ui.AnimatedCover().always);
    CHECK(f.Logged("[perm]"));
}

TEST_CASE(Interface_TitleNeedsTheWindowPermission) {
    Fixture f;
    auto denied = f.Make("title-no", "extension", "", R"(Ampify.ui.title.set("Demo");)");
    CHECK(!denied->Start());

    auto allowed = f.Make("title-yes", "extension", R"("ui.window")", R"(Ampify.ui.title.set("Demo");)");
    CHECK(allowed->Start());
    CHECK(f.host.ui.Title("title-yes") == std::optional<std::string>("Demo"));
}

TEST_CASE(Interface_ASurfaceCarriesTheElementNameUntilItSetsATitle) {
    Fixture f;
    auto plain = f.Make("plain", "app", R"("ui.page")", R"(Ampify.ui.page.register("/plain", { type: "text" });)");
    CHECK(plain->Start());
    CHECK(f.host.ui.Title("plain") == std::optional<std::string>("Demo"));

    auto titled = f.Make("titled", "extension", R"("ui.window")", R"(Ampify.ui.title.set("Other");)");
    CHECK(titled->Start());
    CHECK(f.host.ui.Title("titled") == std::optional<std::string>("Other"));
}

TEST_CASE(Interface_TheElementNameFollowsTheDisplayLanguage) {
    Fixture f;
    ampify::test::ElementFolder folder(
        {.id = "translated", .extra = R"("translations":{"fr":{"name":"Démo","description":"Essai."}})"}, "");
    ampify::test::LanguageScope french("fr");
    ampify::ScriptExtension element(folder.manifest, folder.dir.path(), f.host, f.journal);
    CHECK(element.Start());
    CHECK(f.host.ui.Title("translated") == std::optional<std::string>("Démo"));
}

TEST_CASE(Interface_StopRemovesWhatTheElementAdded) {
    Fixture f;
    auto element = f.Make("gone", "extension", R"("ui.topbar", "ui.panel")",
                          R"(Ampify.ui.topbar.addButton({ onClick: () => {} }); Ampify.ui.panel.register("bar", { type: "text" });)");
    CHECK(element->Start());
    CHECK(f.host.ui.Controls().size() == 1);
    element->Stop();
    CHECK(f.host.ui.Controls().empty());
    CHECK(!f.host.ui.Panel("gone", "bar").has_value());
}
