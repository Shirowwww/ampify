// The portable half of the native renderer. The Windows half (src/win/ui/ui_renderer.cpp, src/win/ui/ui_service.cpp)
// follows these decisions and is only compiled by the MSVC job with the WinUI projection.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../src/core/kit/address_order.hpp"
#include "../../src/core/base/i18n.hpp"
#include "../../src/core/base/settings.hpp"
#include "../../src/core/base/settings_catalog.hpp"
#include "../../src/core/theme/accent.hpp"
#include "../../src/core/ui/ui_model.hpp"
#include "../../src/core/ui_render/apple_symbols.hpp"
#include "../../src/core/ui_render/apple_tweaks.hpp"
#include "../../src/core/ui_render/setting_homes.hpp"
#include "../../src/core/ui_render/mods.hpp"
#include "../../src/core/ui_render/probe.hpp"
#include "../../src/core/ui_render/render_tree.hpp"
#include "../../src/core/ui_render/style.hpp"
#include "../../src/core/ui_render/surfaces.hpp"
#include "../../src/core/ui_render/svg_icon.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

namespace fs = std::filesystem;
using namespace ampify::uirender;
using ampify::Settings;

ampify::Json Parse(const std::string& text) {
    std::optional<ampify::Json> value = ampify::Json::Parse(text);
    return value ? *value : ampify::Json();
}

RenderNode Tree(const std::string& text) {
    return BuildRenderTree(Parse(text), "panel-test");
}

// A fake native widget tree that applies patches the way src/win/ui/ui_renderer.cpp does: Keep and Update reuse the widget,
// Create and Replace build a new one. Each widget has a serial number, so a test sees whether a control survived.
struct Widget {
    int serial = 0;
    std::string type;
    std::string label;
    std::vector<std::shared_ptr<Widget>> children;
};

struct FakeRenderer {
    int nextSerial = 1;
    int built = 0;

    std::shared_ptr<Widget> Build(const RenderNode& node) {
        auto widget = std::make_shared<Widget>();
        widget->serial = nextSerial++;
        widget->type = node.type;
        widget->label = node.Text("label", node.Text("text"));
        built++;
        for (const RenderNode& child : node.children) widget->children.push_back(Build(child));
        return widget;
    }

    std::shared_ptr<Widget> Apply(const Patch& patch, std::shared_ptr<Widget> existing) {
        if (patch.op == PatchOp::Create || patch.op == PatchOp::Replace) return Build(*patch.node);
        if (patch.op == PatchOp::Update) existing->label = patch.node->Text("label", patch.node->Text("text"));
        std::vector<std::shared_ptr<Widget>> next;
        for (const Patch& child : patch.children) {
            next.push_back(Apply(child, child.from >= 0 ? existing->children[child.from] : nullptr));
        }
        existing->children = std::move(next);
        return existing;
    }
};

// Fake XAML tree for the probe: built depth first, parents before children, as the Windows side copies it.
struct FakeTree {
    std::vector<ProbeNode> nodes;

    int Add(int parent, const std::string& className, unsigned flags, const std::string& name = "") {
        ProbeNode node;
        node.parent = parent;
        node.className = className;
        node.flags = flags;
        node.name = name;
        nodes.push_back(node);
        return static_cast<int>(nodes.size()) - 1;
    }
};

const unsigned kStack = kProbePanel | kProbeStackPanel;

using ampify::test::ReadFile;
using ampify::test::WriteFile;

// The manifest.json of an element folder, from the fields of `spec`.
void WriteManifest(const fs::path& folder, const ampify::test::ManifestSpec& spec) {
    ampify::test::WriteElement(folder, ampify::test::ManifestJson(spec));
}

void AddExtension(const fs::path& kit, const std::string& id, const std::string& name) {
    ampify::test::WriteElement(kit / "extensions" / id,
                               {.id = id, .name = name, .author = "x", .description = "Makes " + name},
                               "Ampify.log('ok');");
}

}  // namespace

TEST_CASE(UiRender_NodeIdsFollowPositionsAndKeys) {
    RenderNode root = Tree(R"({"type":"stack","children":[{"type":"text","text":"a"},)"
                           R"({"type":"list","children":[{"type":"text","key":"piste 3","text":"b"},{"type":"text","text":"c"}]}]})");
    CHECK(root.id == "panel-test");
    CHECK(root.children[0].id == "panel-test.0");
    CHECK(root.children[1].children[0].id == "panel-test.1.kpiste-3");
    CHECK(root.children[1].children[1].id == "panel-test.1.1");
    CHECK(root.children[0].Text("text") == "a");
    CHECK(root.attributes.count("type") == 0);
    CHECK(CountNodes(root) == 5);
}

TEST_CASE(UiRender_RepeatedKeysFallBackToThePosition) {
    RenderNode root = Tree(R"({"type":"list","children":[{"type":"text","key":"x"},{"type":"text","key":"x"}]})");
    CHECK(root.children[0].id == "panel-test.kx");
    CHECK(root.children[1].id == "panel-test.1");
}

TEST_CASE(UiRender_ElementNamesAreSafeForXaml) {
    CHECK(ElementName("react-panel", "panel-react-panel.0.1") == "AMPIFY_react-panel_panel-react-panel.0.1");
    CHECK(ElementName("a b", "x/y") == "AMPIFY_a_b_x_y");
    CHECK(SurfaceNodeId("page", "/stats/top") == "page-stats-top");
    CHECK(SurfaceNodeId("popup", "") == "popup-main");
    CHECK(IsOwnName("AMPIFY_ModsCard"));
    CHECK(IsOwnName("AmpifyThemeSection"));
    CHECK(!IsOwnName("AMExclusiveModeCard"));
    CHECK(IsForeignModName("AMExclusiveModeCard"));

    // A dialog of Ampify's is the one own element a theme dresses.
    CHECK(DialogName("bookmarks", "list") == "AMPIFY_bookmarks_list_dialog");
    CHECK(IsDialogName(DialogName("bookmarks", "list")));
    CHECK(!IsDialogName(ElementName("bookmarks", "list")));
    CHECK(!IsDialogName("Apple_dialog"));
}

TEST_CASE(UiRender_AttributesReadAsTextNumberAndBoolean) {
    RenderNode node = Tree(R"({"type":"slider","min":5,"max":"120","value":30.5,"disabled":true,"label":"Length"})");
    CHECK(node.Number("min", 0) == 5);
    CHECK(node.Number("max", 0) == 120);
    CHECK(node.Text("min") == "5");
    CHECK(node.Bool("disabled", false));
    CHECK(!node.Bool("checked", false));
    CHECK(node.Text("label") == "Length");
    CHECK(node.Text("absent", "x") == "x");
}

TEST_CASE(UiRender_FirstRenderCreatesEverything) {
    RenderNode next = Tree(R"({"type":"stack","children":[{"type":"text","text":"a"}]})");
    Patch patch = Reconcile(nullptr, next);
    CHECK(patch.op == PatchOp::Create);
    PatchStats stats = CountPatch(patch);
    CHECK(stats.created == 2);
    CHECK(!stats.Unchanged());
}

TEST_CASE(UiRender_SameTreeKeepsEveryControl) {
    std::string text = R"({"type":"stack","children":[{"type":"text","text":"a"},{"type":"button","label":"OK","onClick":3}]})";
    RenderNode old = Tree(text);
    RenderNode next = Tree(text);
    Patch patch = Reconcile(&old, next);
    CHECK(patch.op == PatchOp::Keep);
    CHECK(!patch.reordered);
    CHECK(CountPatch(patch).Unchanged());
    CHECK(CountPatch(patch).kept == 3);
}

TEST_CASE(UiRender_ChangedLabelIsUpdatedInPlace) {
    FakeRenderer renderer;
    RenderNode first = Tree(R"({"type":"stack","children":[{"type":"text","text":"Clicks: 0"},{"type":"button","label":"Add one"}]})");
    std::shared_ptr<Widget> mounted = renderer.Build(first);
    int textSerial = mounted->children[0]->serial;
    int buttonSerial = mounted->children[1]->serial;

    RenderNode second = Tree(R"({"type":"stack","children":[{"type":"text","text":"Clicks: 1"},{"type":"button","label":"Add one"}]})");
    Patch patch = Reconcile(&first, second);
    CHECK(patch.children[0].op == PatchOp::Update);
    CHECK(patch.children[0].changed == std::vector<std::string>{"text"});
    CHECK(patch.children[1].op == PatchOp::Keep);
    CHECK(!patch.reordered);
    mounted = renderer.Apply(patch, mounted);
    CHECK(mounted->children[0]->serial == textSerial);
    CHECK(mounted->children[0]->label == "Clicks: 1");
    CHECK(mounted->children[1]->serial == buttonSerial);
    CHECK(CountPatch(patch).updated == 1);
}

TEST_CASE(UiRender_ChangedTypeIsRebuilt) {
    FakeRenderer renderer;
    RenderNode first = Tree(R"({"type":"stack","children":[{"type":"text","text":"a"}]})");
    std::shared_ptr<Widget> mounted = renderer.Build(first);
    int oldSerial = mounted->children[0]->serial;
    RenderNode second = Tree(R"({"type":"stack","children":[{"type":"button","label":"a"}]})");
    Patch patch = Reconcile(&first, second);
    CHECK(patch.children[0].op == PatchOp::Replace);
    CHECK(patch.reordered);
    mounted = renderer.Apply(patch, mounted);
    CHECK(mounted->children[0]->serial != oldSerial);
    CHECK(mounted->children[0]->type == "button");
    CHECK(CountPatch(patch).replaced == 1);
}

TEST_CASE(UiRender_RemovedAttributeCountsAsChanged) {
    RenderNode first = Tree(R"({"type":"button","label":"a","disabled":true})");
    RenderNode second = Tree(R"({"type":"button","label":"a"})");
    Patch patch = Reconcile(&first, second);
    CHECK(patch.op == PatchOp::Update);
    CHECK(patch.changed == std::vector<std::string>{"disabled"});
}

TEST_CASE(UiRender_KeyedRowsSurviveAnInsertion) {
    FakeRenderer renderer;
    RenderNode first = Tree(R"({"type":"list","children":[{"type":"text","key":"a","text":"A"},{"type":"text","key":"b","text":"B"}]})");
    std::shared_ptr<Widget> mounted = renderer.Build(first);
    int a = mounted->children[0]->serial;
    int b = mounted->children[1]->serial;
    RenderNode second = Tree(R"({"type":"list","children":[{"type":"text","key":"z","text":"Z"},)"
                             R"({"type":"text","key":"a","text":"A"},{"type":"text","key":"b","text":"B"}]})");
    Patch patch = Reconcile(&first, second);
    CHECK(patch.reordered);
    CHECK(patch.children[0].op == PatchOp::Create);
    CHECK(patch.children[1].from == 0);
    CHECK(patch.children[2].from == 1);
    mounted = renderer.Apply(patch, mounted);
    CHECK(mounted->children.size() == 3);
    CHECK(mounted->children[1]->serial == a);
    CHECK(mounted->children[2]->serial == b);
    CHECK(CountPatch(patch).created == 1);
}

TEST_CASE(UiRender_RemovedChildIsReported) {
    RenderNode first = Tree(R"({"type":"stack","children":[{"type":"text","text":"a"},{"type":"text","text":"b"}]})");
    RenderNode second = Tree(R"({"type":"stack","children":[{"type":"text","text":"a"}]})");
    Patch patch = Reconcile(&first, second);
    CHECK(patch.removed == std::vector<int>{1});
    CHECK(patch.reordered);
    CHECK(CountPatch(patch).removed == 1);
}

TEST_CASE(UiRender_SurfacesReportAddedChangedAndRemoved) {
    ampify::UiModel model;
    model.SetPanel("react-panel", "react-panel", Parse(R"({"type":"text","text":"a"})"));
    SurfaceTracker tracker;
    SurfaceChanges first = tracker.Poll(model);
    CHECK(first.added.size() == 1);
    CHECK(first.added[0].kind == SurfaceKind::Panel);
    CHECK(first.added[0].nodeId == "panel-react-panel");
    CHECK(first.added[0].key == "panel|react-panel|react-panel");

    CHECK(tracker.Poll(model).Empty());

    model.SetPanel("react-panel", "react-panel", Parse(R"({"type":"text","text":"b"})"));
    SurfaceChanges second = tracker.Poll(model);
    CHECK(second.changed.size() == 1);
    CHECK(second.changed[0].revision > first.added[0].revision);

    model.SetTitle("react-panel", "My panel");
    CHECK(tracker.Poll(model).changed.size() == 1);

    model.RemoveElement("react-panel");
    SurfaceChanges third = tracker.Poll(model);
    CHECK(third.removed.size() == 1);
    CHECK(third.removed[0].key == "panel|react-panel|react-panel");
}

TEST_CASE(UiRender_SurfacesCoverPopupsPagesControlsAndRoute) {
    ampify::UiModel model;
    model.OpenPopup("x", Parse(R"({"type":"text","text":"1"})"));
    model.OpenPopup("x", Parse(R"({"type":"text","text":"2"})"));
    model.SetPopup("x", "main", Parse(R"({"type":"text","text":"3"})"));
    model.SetPage("app:stats", "/stats", Parse(R"({"type":"text","text":"p"})"));
    int control = model.AddControl("x", "playbar", "Paroles", "<svg/>");
    model.Navigate("app:stats", "/stats");

    SurfaceTracker tracker;
    SurfaceChanges changes = tracker.Poll(model);
    CHECK(changes.added.size() == 5);
    std::map<std::string, Surface> byKey;
    for (const Surface& surface : changes.added) byKey[surface.key] = surface;
    CHECK(byKey.count("popup|x|#1") == 1);
    CHECK(byKey["popup|x|#2"].nodeId == "popup-open-2");
    CHECK(byKey["popup|x|main"].nodeId == "popup-main");
    CHECK(byKey["page|app:stats|/stats"].nodeId == "page-stats");
    CHECK(byKey["control|x|" + std::to_string(control)].control.label == "Paroles");
    CHECK(changes.route && changes.route->second == "/stats");

    // The route is reported once, until another navigate.
    CHECK(!tracker.Poll(model).route);
    model.ClosePopup("x", "main");
    CHECK(tracker.Poll(model).removed.size() == 1);
}

TEST_CASE(UiRender_AnApplePlayerRequestIsReportedOnce) {
    ampify::UiModel model;
    SurfaceTracker tracker;
    CHECK(!tracker.Poll(model).applePlayer);

    model.RequestApplePlayer();
    SurfaceChanges changes = tracker.Poll(model);
    CHECK(changes.applePlayer);
    CHECK(!changes.Empty());
    CHECK(!tracker.Poll(model).applePlayer);
}

TEST_CASE(UiRender_AMiniPlayerRequestAndItsWishesAreReportedOnce) {
    ampify::UiModel model;
    SurfaceTracker tracker;
    SurfaceChanges first = tracker.Poll(model);
    CHECK(!first.miniPlayerAction);
    CHECK(!first.miniPlayer);

    model.RequestMiniPlayer(ampify::MiniPlayerAction::Toggle);
    model.SetMiniPlayer("x", 0.5, false, "");
    SurfaceChanges changes = tracker.Poll(model);
    CHECK(changes.miniPlayerAction == ampify::MiniPlayerAction::Toggle);
    CHECK(changes.miniPlayer && changes.miniPlayer->opacity == 0.5);
    CHECK(!changes.Empty());
    SurfaceChanges again = tracker.Poll(model);
    CHECK(!again.miniPlayerAction);
    CHECK(!again.miniPlayer);
}

TEST_CASE(UiRender_TheModelTellsEachChangeAndNothingElse) {
    ampify::UiModel model;
    int heard = 0;
    model.OnChange([&] { heard++; });
    const std::uint64_t start = model.Version();

    model.SetPanel("x", "x", Parse(R"({"type":"text","text":"a"})"));
    CHECK(model.Version() == start + 1);
    CHECK(heard == 1);

    // Reading and reserving callback ids change nothing that shows.
    (void)model.Panels();
    (void)model.Controls();
    (void)model.ReserveId();
    CHECK(model.Version() == start + 1);
    CHECK(heard == 1);

    int control = model.AddControl("x", "playbar", "A", "<svg/>");
    model.SetControlActive("x", control, true);
    model.Navigate("x", "/a");
    CHECK(heard == 4);

    SurfaceTracker tracker;
    CHECK(!tracker.Poll(model).Empty());
    CHECK(tracker.Version() == model.Version());
    CHECK(tracker.Poll(model).Empty());

    model.OnChange(nullptr);
    model.SetTitle("x", "Title");
    CHECK(heard == 4);
    CHECK(tracker.Poll(model).changed.size() == 1);
}

TEST_CASE(UiRender_SwitchingAButtonOnOrOffIsAChangeOfItsSurface) {
    ampify::UiModel model;
    int control = model.AddControl("x", "playbar", "Probe", "\xEE\x9C\xB4");
    SurfaceTracker tracker;
    CHECK(tracker.Poll(model).added.size() == 1);
    CHECK(tracker.Poll(model).Empty());

    CHECK(model.SetControlActive("x", control, true));
    SurfaceChanges on = tracker.Poll(model);
    CHECK(on.changed.size() == 1);
    CHECK(on.changed.size() == 1 && on.changed[0].control.active);

    CHECK(model.SetControlActive("x", control, false));
    SurfaceChanges off = tracker.Poll(model);
    CHECK(off.changed.size() == 1);
    CHECK(off.changed.size() == 1 && !off.changed[0].control.active);
}

TEST_CASE(UiRender_SettingsAnchorIsTheStackWithTheMostToggles) {
    FakeTree tree;
    int root = tree.Add(-1, "Microsoft.UI.Xaml.Controls.Grid", kProbePanel | kProbeGrid);
    int frame = tree.Add(root, "Microsoft.UI.Xaml.Controls.Frame", kProbeFrame);
    int page = tree.Add(frame, "AppleMusicWin.Views.PlaybackSettingsPage", kProbePage | kProbeUserControl);
    int outer = tree.Add(page, "Microsoft.UI.Xaml.Controls.StackPanel", kStack);
    int header = tree.Add(outer, "Microsoft.UI.Xaml.Controls.StackPanel", kStack);
    tree.Add(header, "Microsoft.UI.Xaml.Controls.TextBlock", kProbeTextBlock);
    int row1 = tree.Add(outer, "Microsoft.UI.Xaml.Controls.Border", kProbeBorder);
    tree.Add(row1, "Microsoft.UI.Xaml.Controls.ToggleSwitch", kProbeToggleSwitch);
    int row2 = tree.Add(outer, "Microsoft.UI.Xaml.Controls.Border", kProbeBorder);
    int inner = tree.Add(row2, "Microsoft.UI.Xaml.Controls.StackPanel", kStack);
    tree.Add(inner, "Microsoft.UI.Xaml.Controls.ToggleSwitch", kProbeToggleSwitch);
    int foreign = tree.Add(outer, "Microsoft.UI.Xaml.Controls.Border", kProbeBorder, "AMExclusiveModeCard");
    tree.Add(foreign, "Microsoft.UI.Xaml.Controls.ToggleSwitch", kProbeToggleSwitch, "AMExclusiveModeToggle");
    int ours = tree.Add(outer, "Microsoft.UI.Xaml.Controls.Border", kProbeBorder, "AMPIFY_ModsCard");
    int ourStack = tree.Add(ours, "Microsoft.UI.Xaml.Controls.StackPanel", kStack);
    for (int i = 0; i < 5; i++) tree.Add(ourStack, "Microsoft.UI.Xaml.Controls.ToggleSwitch", kProbeToggleSwitch);

    std::optional<int> found = FindByClass(tree.nodes, "PlaybackSettingsPage");
    CHECK(found && *found == page);
    std::optional<int> anchor = ChooseSettingsAnchor(tree.nodes, page);
    CHECK(anchor && *anchor == outer);  // not the kit's own stack, even with five toggles
    std::optional<int> row = ChooseTemplateRow(tree.nodes, outer);
    CHECK(row && *row == row2);  // the last native row, not AMExclusive's nor ours
    std::optional<int> toggle = LastNativeOf(tree.nodes, outer, kProbeToggleSwitch);
    CHECK(toggle && tree.nodes[*toggle].parent == inner);
    CHECK(InsideModElement(tree.nodes, foreign + 1));
    CHECK(!InsideModElement(tree.nodes, inner));
}

TEST_CASE(UiRender_AMenuIsAboutTheItemItsPlayEntryQuotes) {
    // Apple Music's French menus put a narrow no-break space inside the guillemets.
    CHECK(QuotedMenuName({"Ajouter \xC3\xA0 la playlist", "Lire \xC2\xAB\xE2\x80\xAFMerci\xE2\x80\xAF\xC2\xBB"}) == "Merci");
    CHECK(QuotedMenuName({"Lire \xC2\xAB\xC2\xA0Merci\xC2\xA0\xC2\xBB"}) == "Merci");
    CHECK(QuotedMenuName({"Play \xE2\x80\x9CMerci\xE2\x80\x9D"}) == "Merci");
    CHECK(QuotedMenuName({"\xE2\x80\x9EMerci\xE2\x80\x9C wiedergeben"}) == "Merci");
    CHECK(QuotedMenuName({"Play \"Merci\""}) == "Merci");
    // A name that holds quotes itself keeps them: from the first opening quote to the last closing one.
    CHECK(QuotedMenuName({"Lire \xC2\xAB Le \xC2\xAB grand \xC2\xBB soir \xC2\xBB"}) == "Le \xC2\xAB grand \xC2\xBB soir");
    // A menu of options quotes nothing; empty quotes do not name an item.
    CHECK(QuotedMenuName({"Trier par titre", "Trier par artiste"}).empty());
    CHECK(QuotedMenuName({"Lire \xC2\xAB  \xC2\xBB", "Partager \xE2\x80\x9CSurvival\xE2\x80\x9D"}) == "Survival");
    CHECK(QuotedMenuName({"Say \""}).empty());
    CHECK(QuotedMenuName({}).empty());
}

TEST_CASE(UiRender_PageWithoutTogglesHasNoAnchor) {
    FakeTree tree;
    int page = tree.Add(-1, "AppleMusicWin.Views.PlaybackSettingsPage", kProbePage);
    tree.Add(page, "Microsoft.UI.Xaml.Controls.StackPanel", kStack);
    CHECK(!ChooseSettingsAnchor(tree.nodes, page));
    CHECK(!FindByClass(tree.nodes, "GeneralSettingsPage"));
}

TEST_CASE(UiRender_DiscoveryDoesNotWalkIntoListsButtonsOrKitElements) {
    ProbeNode list;
    list.flags = kProbeItemsControl;
    ProbeNode button;
    button.flags = kProbeButtonBase;
    ProbeNode repeater;
    repeater.flags = kProbeItemsRepeater;
    ProbeNode ours;
    ours.name = "AMPIFY_PanelHost";
    ProbeNode grid;
    grid.flags = kProbePanel;
    ProbeNode foreign;
    foreign.name = "AMExclusiveModeCard";
    CHECK(!ShouldDescend(list));
    CHECK(!ShouldDescend(button));
    CHECK(!ShouldDescend(repeater));
    CHECK(!ShouldDescend(ours));
    CHECK(ShouldDescend(grid));
    CHECK(ShouldDescend(foreign));  // walked (read only), never changed
}

TEST_CASE(UiRender_AnInertNodeMakesItsWholeSubtreeInert) {
    RenderNode node = Tree(R"({"type":"row","children":[{"type":"stack","inert":true,"children":[)"
                           R"({"type":"row","children":[{"type":"button","label":"Play"}]}]},{"type":"button","label":"Next"}]})");
    CHECK(!node.Bool("inert", false));
    CHECK(node.children[0].Bool("inert", false));
    CHECK(node.children[0].children[0].Bool("inert", false));
    CHECK(node.children[0].children[0].children[0].Bool("inert", false));
    CHECK(!node.children[1].Bool("inert", false));
}

TEST_CASE(UiRender_FadingControlsOutUpdatesEveryControlUnderThem) {
    RenderNode shown = Tree(R"({"type":"stack","opacity":1,"children":[{"type":"button","label":"Play"}]})");
    RenderNode faded = Tree(R"({"type":"stack","opacity":0,"inert":true,"children":[{"type":"button","label":"Play"}]})");
    Patch patch = Reconcile(&shown, faded);
    CHECK(patch.op == PatchOp::Update);
    CHECK(patch.children[0].op == PatchOp::Update);
    CHECK(patch.children[0].changed == std::vector<std::string>{"inert"});
    Patch back = Reconcile(&faded, shown);
    CHECK(back.children[0].changed == std::vector<std::string>{"inert"});
}

TEST_CASE(UiRender_PlaybarButtonGoesAfterTheTransportButtons) {
    FakeTree tree;
    int root = tree.Add(-1, "Grid", kProbePanel | kProbeGrid);
    int bar = tree.Add(root, "StackPanel", kStack | kProbeHorizontal);
    tree.Add(bar, "Button", kProbeButtonBase, "TransportControl_SkipBack");
    tree.Add(bar, "Button", kProbeButtonBase, "TransportControl_PlayPauseStop");
    int wrapper = tree.Add(bar, "ContentPresenter", 0);
    int skip = tree.Add(wrapper, "Button", kProbeButtonBase, "TransportControl_SkipForward");
    std::optional<Insertion> insertion = ChoosePlaybarInsertion(tree.nodes);
    CHECK(insertion && insertion->parent == bar);
    CHECK(insertion && insertion->after == wrapper);
    CHECK(insertion && insertion->styleFrom == skip);
}

TEST_CASE(UiRender_PlaybarButtonJoinsTheToggleButtonsOn1792) {
    FakeTree tree;
    int root = tree.Add(-1, "Grid", kProbePanel | kProbeGrid, "TransportBar");
    int bar = tree.Add(root, "StackPanel", kStack | kProbeHorizontal);
    tree.Add(bar, "Button", kProbeButtonBase, "TransportControl_SkipForward");
    int toggles = tree.Add(root, "StackPanel", kStack | kProbeHorizontal, "NowPlayingToggleButtons");
    int lyrics = tree.Add(toggles, "ToggleButton", kProbeButtonBase, "LyricsToggleButton");
    std::optional<Insertion> insertion = ChoosePlaybarInsertion(tree.nodes);
    CHECK(insertion && insertion->parent == toggles);
    CHECK(insertion && insertion->after == -1);
    CHECK(insertion && insertion->styleFrom == lyrics);
}

TEST_CASE(UiRender_PlaybarButtonGoesBesideTheVolume) {
    FakeTree tree;
    int root = tree.Add(-1, "Grid", kProbePanel | kProbeGrid, "TransportBar");
    int toggles = tree.Add(root, "StackPanel", kStack | kProbeHorizontal, "NowPlayingToggleButtons");
    int volume = tree.Add(toggles, "VolumeControl", 0, "VolumeControl");
    tree.Add(volume, "Button", kProbeButtonBase, "VolumeButton");
    tree.Add(toggles, "ToggleButton", kProbeButtonBase, "LyricsToggleButton");
    std::optional<Insertion> insertion = ChoosePlaybarInsertion(tree.nodes, "volume");
    CHECK(insertion && insertion->parent == toggles);
    CHECK(insertion && insertion->after == volume);
    // Unknown, or no volume in the bar: at the end, as without `beside`.
    std::optional<Insertion> unknown = ChoosePlaybarInsertion(tree.nodes, "airplay");
    CHECK(unknown && unknown->after == -1);
    CHECK(IsPlaybarNeighbour("volume"));
    CHECK(!IsPlaybarNeighbour("airplay"));
    CHECK(!IsPlaybarNeighbour(""));
}

TEST_CASE(UiRender_TopbarButtonGoesAfterAppleMusicsToggleButtons) {
    FakeTree tree;
    int root = tree.Add(-1, "Grid", kProbePanel | kProbeGrid, "TransportBar");
    tree.Add(root, "AutoSuggestBox", kProbeAutoSuggest);
    int toggles = tree.Add(root, "StackPanel", kStack | kProbeHorizontal, "NowPlayingToggleButtons");
    int volume = tree.Add(toggles, "ToggleButton", kProbeButtonBase, "VolumeControl");
    std::optional<Insertion> insertion = ChooseTopbarInsertion(tree.nodes);
    CHECK(insertion && insertion->parent == toggles);
    CHECK(insertion && insertion->after == -1);
    CHECK(insertion && insertion->styleFrom == volume);
}

TEST_CASE(UiRender_TopbarButtonGoesBesideTheSearchBox) {
    FakeTree tree;
    int root = tree.Add(-1, "Grid", kProbePanel | kProbeGrid);
    int nav = tree.Add(root, "NavigationView", kProbeNavigationView);
    int bar = tree.Add(nav, "StackPanel", kStack | kProbeHorizontal);
    tree.Add(bar, "AutoSuggestBox", kProbeAutoSuggest);
    int button = tree.Add(bar, "Button", kProbeButtonBase);
    std::optional<Insertion> insertion = ChooseTopbarInsertion(tree.nodes);
    CHECK(insertion && insertion->parent == bar);
    CHECK(insertion && insertion->styleFrom == button);

    FakeTree empty;
    empty.Add(-1, "Grid", kProbePanel);
    CHECK(!ChooseTopbarInsertion(empty.nodes));
    CHECK(!ChoosePlaybarInsertion(empty.nodes));
}

TEST_CASE(UiRender_BoundedWalkStopsAtTheLimit) {
    // A wide fake tree: 1 root with 2000 children. The walk sees at most 512 nodes.
    struct Node {
        int id;
        std::vector<Node*> children;
    };
    std::vector<std::unique_ptr<Node>> storage;
    storage.push_back(std::make_unique<Node>(Node{0, {}}));
    for (int i = 1; i <= 2000; i++) {
        storage.push_back(std::make_unique<Node>(Node{i, {}}));
        storage[0]->children.push_back(storage.back().get());
    }
    std::size_t visited = WalkBounded(
        storage[0].get(), [](Node* node) { return static_cast<std::uintptr_t>(node->id) + 1; },
        [](Node* node, auto push) {
            for (Node* child : node->children) {
                if (!push(child)) break;
            }
        });
    CHECK(visited == 512);

    std::size_t small = WalkBounded(
        storage[1].get(), [](Node* node) { return static_cast<std::uintptr_t>(node->id) + 1; },
        [](Node*, auto) {});
    CHECK(small == 1);
}

TEST_CASE(UiRender_ABurstOfChangesShowsAtOnceAndAnEndlessOneFourTimesASecond) {
    using ampify::uirender::ReadingBudget;
    using std::chrono::milliseconds;
    const ReadingBudget::Clock::time_point start{std::chrono::hours(1)};
    ReadingBudget budget(start);
    CHECK(budget.Take(start));
    CHECK(!budget.Take(start + milliseconds(20)));  // the last reading is too close
    CHECK(budget.Next() == start + milliseconds(33));

    // Redrawn at every frame for a minute: a second and some of quick readings, then four a second.
    int first = 0, later = 0;
    for (int ms = 33; ms < 60000; ms += 8) {
        if (budget.Take(start + milliseconds(ms))) (ms < 2000 ? first : later)++;
    }
    CHECK(first >= 40 && first <= 48);
    CHECK(later >= 225 && later <= 235);

    // At rest for ten seconds, it has all its quick readings again.
    int again = 0;
    for (int ms = 70000; ms < 71400; ms += 8) again += budget.Take(start + milliseconds(ms));
    CHECK(again >= 35);
}

TEST_CASE(UiRender_RefreshTicketQueuesOnceAndCloses) {
    RefreshTicket ticket;
    std::uint64_t first = ticket.Request();
    CHECK(first != 0);
    CHECK(ticket.Request() == 0);  // already queued
    CHECK(!ticket.Take(first + 1));
    CHECK(ticket.Take(first));
    CHECK(!ticket.Take(first));  // a ticket is taken once
    std::uint64_t second = ticket.Request();
    CHECK(second > first);

    ticket.ArmLayout(1000);
    CHECK(ticket.OnLayout(1100));
    CHECK(ticket.OnLayout(1200));
    CHECK(ticket.OnLayout(1300));
    CHECK(ticket.OnLayout(1400));
    CHECK(!ticket.OnLayout(1500));  // four wake-ups at most
    ticket.ArmLayout(2000);
    CHECK(!ticket.OnLayout(2800));  // past 750 ms

    ticket.Close();
    CHECK(ticket.Closed());
    CHECK(!ticket.Take(second));
    CHECK(ticket.Request() == 0);
}

TEST_CASE(UiRender_ModsListsValidExtensionsWithTheirState) {
    ampify::test::ScratchDir kit("mods-list");
    AddExtension(kit, "react-panel", "React panel");
    AddExtension(kit, "hello-extension", "Hello");
    WriteFile(kit / "extensions" / "broken" / "manifest.json", "{");
    WriteFile(kit / "extensions" / ".tmp-install" / "manifest.json", "{}");
    WriteFile(kit / "settings.txt", "extensions.react-panel.enabled = true\n");

    std::vector<ModEntry> mods = ListMods(kit);
    CHECK(mods.size() == 2);
    if (mods.size() == 2) {
        CHECK(mods[0].id == "hello-extension");  // sorted by name: Hello, React panel
        CHECK(!mods[0].enabled);
        CHECK(mods[1].id == "react-panel");
        CHECK(mods[1].enabled);
        CHECK(mods[1].description == "Makes React panel");
    }
    CHECK(ListMods(ampify::test::ScratchDir("mods-empty")).empty());
}

TEST_CASE(UiRender_ModsShowTheTranslationOfTheLanguageElseTheEnglishText) {
    ampify::test::ScratchDir kit("mods-translated");
    WriteManifest(kit / "extensions" / "clock",
                  {.id = "clock", .name = "Clock", .author = "x", .description = "Time.",
                   .extra = R"("translations":{"fr":{"name":"Horloge","description":"L'heure."}})"});
    WriteFile(kit / "extensions" / "clock" / "main.js", "");
    WriteManifest(kit / "extensions" / "plain", {.id = "plain", .name = "Plain", .author = "x", .description = "Text."});
    WriteFile(kit / "extensions" / "plain" / "main.js", "");

    std::vector<ModEntry> mods = ListMods(kit);
    CHECK(mods.size() == 2);
    if (mods.size() != 2) return;
    const ModEntry& clock = mods[0].id == "clock" ? mods[0] : mods[1];
    const ModEntry& plain = mods[0].id == "clock" ? mods[1] : mods[0];
    CHECK(clock.NameIn("fr") == "Horloge");
    CHECK(clock.DescriptionIn("fr") == "L'heure.");
    CHECK(clock.NameIn("en") == "Clock");
    CHECK(clock.DescriptionIn("en") == "Time.");
    CHECK(plain.NameIn("fr") == "Plain");
    CHECK(plain.DescriptionIn("fr") == "Text.");
}

TEST_CASE(UiRender_AShortcutSaysWhichSettingAlreadyHasIt) {
    ampify::test::ScratchDir kit("mods-shortcuts");
    WriteManifest(kit / "extensions" / "skip",
                  {.id = "skip", .name = "Skip", .author = "x", .description = "Keys.",
                   .extra = R"("settings":[{"key":"next","label":"Next","type":"shortcut","default":"Ctrl+Alt+Right"},)"
                            R"({"key":"back","label":"Back","type":"shortcut","default":""}],)"
                            R"("translations":{"fr":{"name":"Sauter","description":"Touches.","settings":{"next":"Suivant"}}})"});
    WriteFile(kit / "extensions" / "skip" / "main.js", "");
    WriteManifest(kit / "extensions" / "mini",
                  {.id = "mini", .name = "Mini", .author = "x", .description = "Window.",
                   .extra = R"("settings":[{"key":"open","label":"Open","type":"shortcut","default":"Ctrl+Alt+K"}])"});
    WriteFile(kit / "extensions" / "mini" / "main.js", "");
    WriteFile(kit / "settings.txt", "extensions.mini.enabled = true\nextensions.mini.open = control+alt+k\n");

    std::vector<ModEntry> mods = ListMods(kit);
    CHECK(ShortcutTakenBy(mods, "skip", "back", "Ctrl+Alt+Right", "fr") == "Suivant");
    CHECK(ShortcutTakenBy(mods, "skip", "back", "Ctrl+Alt+Right", "en") == "Next");
    CHECK(ShortcutTakenBy(mods, "skip", "next", "Ctrl+Alt+Right", "en").empty());  // its own
    CHECK(ShortcutTakenBy(mods, "skip", "back", "Ctrl+Alt+K", "en") == "Mini");    // however it was typed
    CHECK(ShortcutTakenBy(mods, "skip", "back", "Ctrl+Alt+J", "en").empty());

    WriteFile(kit / "settings.txt", "extensions.mini.enabled = false\n");
    CHECK(ShortcutTakenBy(ListMods(kit), "skip", "back", "Ctrl+Alt+K", "en").empty());  // off: it binds nothing
}

TEST_CASE(UiRender_ModsSwitchWritesTheSettingAndAReloadRequest) {
    ampify::test::ScratchDir kit("mods-switch");
    WriteFile(kit / "settings.txt", "theme.active = midnight\n");
    WriteFile(kit / "reload.txt", "1700000000\n");
    std::string error;
    CHECK(SwitchMod(kit, "react-panel", true, error));
    CHECK(SwitchMod(kit, "react-panel", false, error));
    CHECK(error.empty());
    std::string settings = ReadFile(kit / "settings.txt");
    CHECK(settings.find("extensions.react-panel.enabled") != std::string::npos);
    CHECK(settings.find("theme.active = midnight") != std::string::npos);
    CHECK(ReadFile(kit / "reload.txt") == "1700000000\nstart react-panel\nstop react-panel\n");

    CHECK(!SwitchMod(kit, "app:stats", true, error));
    CHECK(!error.empty());
    CHECK(!SwitchMod(kit, "../x", true, error));
}

TEST_CASE(UiRender_TheBuiltInLevelerIsReadAndSwitchedLikeAnExtension) {
    ampify::test::ScratchDir kit("mods-leveler");
    WriteFile(kit / "settings.txt", "theme.active = midnight\n");
    WriteFile(kit / "reload.txt", "");
    CHECK(!IsModOn(kit, "atmos-leveler"));  // off until asked for: it changes the sound
    std::string error;
    CHECK(SwitchMod(kit, "atmos-leveler", true, error));
    CHECK(IsModOn(kit, "atmos-leveler"));
    CHECK(ReadFile(kit / "reload.txt") == "start atmos-leveler\n");
    CHECK(SwitchMod(kit, "atmos-leveler", false, error));
    CHECK(!IsModOn(kit, "atmos-leveler"));
    CHECK(error.empty());
}

TEST_CASE(UiRender_SwitchingAnElementOnTurnsOnTheServicesItAsksFor) {
    ampify::test::ScratchDir kit("mods-services");
    WriteManifest(kit / "extensions" / "presence", {.id = "presence", .name = "Presence", .author = "x",
                                                    .description = "Discord.",
                                                    .permissions = R"("ipc.discord","ui.tray")"});
    WriteFile(kit / "extensions" / "presence" / "main.js", "");
    WriteFile(kit / "settings.txt", "tray.enabled = 0\n");
    std::string error;
    CHECK(SwitchMod(kit, "presence", true, error));
    Settings settings;
    settings.Load((kit / "settings.txt").string());
    CHECK(settings.GetBool("discord.enabled", false));
    CHECK(settings.GetBool("tray.enabled", false));
    CHECK(!settings.GetBool("midi.enabled", false));  // not asked for

    // Switching it off leaves the services as they are: another element may use them.
    CHECK(SwitchMod(kit, "presence", false, error));
    settings.Load((kit / "settings.txt").string());
    CHECK(settings.GetBool("discord.enabled", false));
}

TEST_CASE(UiRender_ModsCarryTheirDeclaredSettingsAndValues) {
    ampify::test::ScratchDir kit("mods-settings");
    WriteManifest(kit / "extensions" / "clock",
                  {.id = "clock", .name = "Clock", .author = "x", .description = "Time.", .extra = R"("settings":[)"
                   R"({"key":"seconds","label":"Seconds","type":"toggle","default":true},)"
                   R"({"key":"side","label":"Side","type":"choice","options":["Left","Right"],"default":"Left"}])"});
    WriteFile(kit / "extensions" / "clock" / "main.js", "");
    WriteFile(kit / "settings.txt", "extensions.clock.side = Right\n");

    std::vector<ModEntry> mods = ListMods(kit);
    CHECK(mods.size() == 1);
    if (mods.size() != 1) return;
    CHECK(mods[0].settings.size() == 2);
    CHECK(mods[0].values == std::vector<std::string>({"true", "Right"}));  // the default, then the stored value
}

TEST_CASE(UiRender_AShortcutIsWrittenOneWayAndCanBeTurnedOff) {
    ampify::test::ScratchDir kit("mods-shortcut");
    WriteManifest(kit / "extensions" / "clock",
                  {.id = "clock", .name = "Clock", .author = "x", .description = "Time.", .extra = R"("settings":[)"
                   R"({"key":"skip","label":"Skip","type":"shortcut","default":"Ctrl+Alt+Right"}])"});
    WriteFile(kit / "extensions" / "clock" / "main.js", "");
    std::string error;
    auto now = [&] { return ampify::uirender::ElementSettings(kit, "extension", "clock")->values.at(0); };
    CHECK(ampify::uirender::ChangeElementSetting(kit, "extension", "clock", "skip", "alt+k", error));
    CHECK(now() == "Alt+K");
    CHECK(!ampify::uirender::ChangeElementSetting(kit, "extension", "clock", "skip", "K", error));
    CHECK(now() == "Alt+K");
    CHECK(ampify::uirender::ChangeElementSetting(kit, "extension", "clock", "skip", "", error));
    CHECK(now() == "");
    CHECK(ampify::uirender::ResetElementValues(kit, "extension", "clock", {"skip"}, error));
    CHECK(now() == "Ctrl+Alt+Right");
}

TEST_CASE(UiRender_ModsSettingIsWrittenAndRestartsTheExtension) {
    ampify::test::ScratchDir kit("mods-setting");
    WriteFile(kit / "settings.txt", "extensions.clock.enabled = true\n");
    WriteFile(kit / "reload.txt", "");
    std::string error;
    CHECK(SetElementSetting(kit, {ampify::ElementKind::Extension, "clock"}, "side", "Right", error));
    CHECK(SetElementSetting(kit, {ampify::ElementKind::Extension, "clock"}, "greeting", "two\nlines", error));
    CHECK(error.empty());
    std::string settings = ReadFile(kit / "settings.txt");
    CHECK(settings.find("extensions.clock.side = Right") != std::string::npos);
    CHECK(settings.find("extensions.clock.greeting = two lines") != std::string::npos);
    CHECK(settings.find("extensions.clock.enabled = true") != std::string::npos);
    CHECK(ReadFile(kit / "reload.txt") == "restart clock\nrestart clock\n");

    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Extension, "clock"}, "enabled", "false", error));
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Extension, "clock"}, "a.b", "1", error));
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Extension, "app:clock"}, "side", "Left", error));
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Extension, "../x"}, "side", "Left", error));
    CHECK(ReadFile(kit / "settings.txt").find("extensions.clock.enabled = true") != std::string::npos);
}

TEST_CASE(UiRender_ModsSettingLeavesAnUnreadableSettingsFileAlone) {
    ampify::test::ScratchDir kit("mods-unreadable");
    fs::create_directories(kit / "settings.txt");  // exists, but cannot be read as a file
    std::string error;
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Extension, "clock"}, "side", "Right", error));
    CHECK(error.rfind("cannot read: ", 0) == 0);
    error.clear();
    CHECK(!SwitchMod(kit, "clock", true, error));
    CHECK(error.rfind("cannot read: ", 0) == 0);
    CHECK(!fs::exists(kit / "reload.txt"));
}

TEST_CASE(UiRender_TheActiveThemeCarriesItsSettings) {
    ampify::test::ScratchDir kit("theme-settings");
    WriteManifest(kit / "themes" / "night",
                  {.id = "night", .name = "Night", .kind = "theme", .author = "x", .description = "Dark.",
                   .script = false, .extra = R"("colors":"colors.ini","settings":[)"
                   R"({"key":"radius","label":"Corners","type":"number","min":0,"max":24,"default":8},)"
                   R"({"key":"hide-radio","label":"Hide Radio","type":"toggle","default":false}])"});
    WriteFile(kit / "themes" / "night" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteFile(kit / "themes" / "plain" / "colors.ini", "[Base]\nmain = 000000\n");
    CHECK(!ActiveThemeSettings(kit));  // no theme chosen

    WriteFile(kit / "settings.txt", "theme.active = night\nthemes.night.radius = 30\nthemes.night.hide-radio = 1\n");
    std::optional<ModEntry> theme = ActiveThemeSettings(kit);
    CHECK(theme && theme->id == "night" && theme->name == "Night" && theme->kind == ampify::ElementKind::Theme);
    if (theme) CHECK(theme->values == std::vector<std::string>({"8", "true"}));  // 30 is out of bounds

    WriteFile(kit / "settings.txt", "theme.active = plain\n");
    CHECK(!ActiveThemeSettings(kit));  // a theme without settings shows nothing
}

TEST_CASE(UiRender_TheActiveThemeCarriesTheTranslationOfItsSettings) {
    ampify::test::ScratchDir kit("theme-settings-fr");
    WriteManifest(kit / "themes" / "night",
                  {.id = "night", .name = "Night", .kind = "theme", .author = "x", .description = "Dark.",
                   .script = false, .extra = R"("colors":"colors.ini","settings":[)"
                   R"({"key":"play","label":"Play button","type":"choice","options":["White","Green"],"default":"White"}],)"
                   R"("translations":{"fr":{"name":"Nuit","description":"Sombre.","settings":{"play":"Bouton Lecture"},)"
                   R"("options":{"White":"Blanc","Green":"Vert"}}})"});
    WriteFile(kit / "themes" / "night" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::optional<ModEntry> theme = ActiveThemeSettings(kit);
    CHECK(theme && theme->NameIn("fr") == "Nuit");
    if (!theme || !theme->translations.count("fr")) return;
    const ampify::ManifestText& fr = theme->translations.at("fr");
    CHECK(fr.settings.at("play") == "Bouton Lecture");
    CHECK(fr.options.at("Green") == "Vert");
}

TEST_CASE(UiRender_AThemeSettingIsWrittenWithoutAReloadRequest) {
    ampify::test::ScratchDir kit("theme-setting");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::string error;
    CHECK(SetElementSetting(kit, {ampify::ElementKind::Theme, "night"}, "radius", "12", error));
    CHECK(error.empty());
    CHECK(ReadFile(kit / "settings.txt").find("themes.night.radius = 12") != std::string::npos);
    CHECK(ReadFile(kit / "settings.txt").find("theme.active = night") != std::string::npos);
    CHECK(!fs::exists(kit / "reload.txt"));
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Theme, "../x"}, "radius", "1", error));
    CHECK(!SetElementSetting(kit, {ampify::ElementKind::Theme, "night"}, "a.b", "1", error));
}

TEST_CASE(UiRender_ThemesAreListedByNameWithTheirTranslation) {
    ampify::test::ScratchDir kit("theme-list");
    WriteManifest(kit / "themes" / "rose",
                  {.id = "rose", .name = "Rose gold", .kind = "theme", .author = "x", .description = "Warm.",
                   .script = false,
                   .extra = R"("colors":"colors.ini","translations":{"fr":{"name":"Or rose","description":"Chaud."}})"});
    WriteFile(kit / "themes" / "rose" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteManifest(kit / "themes" / "aurora", {.id = "aurora", .name = "Aurora", .kind = "theme", .author = "x",
                                              .description = "Cold.", .script = false, .extra = R"("colors":"colors.ini")"});
    WriteFile(kit / "themes" / "aurora" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteFile(kit / "themes" / "snippets" / "readme.txt", "not a theme");
    WriteFile(kit / "themes" / "broken" / "manifest.json", "{");

    std::vector<ModEntry> themes = ListThemes(kit);
    CHECK(themes.size() == 2);
    if (themes.size() != 2) return;
    CHECK(themes[0].id == "aurora" && themes[1].id == "rose");
    CHECK(themes[1].NameIn("fr") == "Or rose");
    CHECK(themes[1].kind == ampify::ElementKind::Theme);
}

TEST_CASE(UiRender_ChoosingAThemeKeepsOnlyASchemeThatStillMeansSomething) {
    ampify::test::ScratchDir kit("theme-choose");
    WriteFile(kit / "settings.txt", "theme.active = night\ntheme.scheme = Dark\nextensions.clock.enabled = true\n");
    std::string error;
    CHECK(ChooseTheme(kit, "night", error));  // the same theme keeps its scheme
    CHECK(ReadFile(kit / "settings.txt").find("theme.scheme = Dark") != std::string::npos);
    CHECK(ChooseTheme(kit, "rose", error));  // another theme starts on its own default scheme
    std::string settings = ReadFile(kit / "settings.txt");
    CHECK(settings.find("theme.active = rose") != std::string::npos);
    CHECK(settings.find("theme.scheme") == std::string::npos);
    CHECK(settings.find("extensions.clock.enabled = true") != std::string::npos);

    WriteFile(kit / "settings.txt", "theme.active = rose\ntheme.scheme = auto\n");
    CHECK(ChooseTheme(kit, "", error));  // none; "auto" follows Windows whatever the theme
    settings = ReadFile(kit / "settings.txt");
    CHECK(settings.find("theme.active = none") != std::string::npos);
    CHECK(settings.find("theme.scheme = auto") != std::string::npos);
    CHECK(!ChooseTheme(kit, "../x", error));
}

TEST_CASE(UiRender_AccentCanFollowTheArtwork) {
    ampify::test::ScratchDir kit("accent-artwork");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::string error;
    CHECK(ChooseAccent(kit, "artwork", error));
    CHECK(ReadFile(kit / "settings.txt").find("theme.accent = artwork") != std::string::npos);
    CHECK(ChosenAccent(kit) == "artwork");
    CHECK(ChooseAccent(kit, "0A84FF", error));
    CHECK(ChosenAccent(kit) == "0A84FF");
    CHECK(!ChooseAccent(kit, "artwrk", error));  // refused: the value stays
    CHECK(ChosenAccent(kit) == "0A84FF");
}

// A colour that does not read puts the last one back in the field: with the artwork's accent it wrote "#artwork" there.
TEST_CASE(UiRender_TheCustomAccentFieldOnlyShowsAColour) {
    CHECK(ampify::uirender::AccentFieldText("0A84FF") == "#0A84FF");
    CHECK(ampify::uirender::AccentFieldText("").empty());
    CHECK(ampify::uirender::AccentFieldText(ampify::uirender::kArtworkAccent).empty());
}

// The engine and the settings window each keep the word; a test is the only thing that keeps them equal.
TEST_CASE(UiRender_ArtworkAccentWordMatchesTheEngine) {
    CHECK(std::string_view(ampify::uirender::kArtworkAccent) == ampify::theme::kArtworkAccent);
}

TEST_CASE(UiRender_AChosenAccentIsWrittenAsSixHexDigitsOrRemoved) {
    ampify::test::ScratchDir kit("accent-choose");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    CHECK(ChosenAccent(kit).empty());  // the theme's own

    std::string error;
    CHECK(ChooseAccent(kit, "#1ed760", error));
    CHECK(ReadFile(kit / "settings.txt").find("theme.accent = 1ED760") != std::string::npos);
    CHECK(ChosenAccent(kit) == "1ED760");
    CHECK(ChooseAccent(kit, "0A84FF", error));
    CHECK(ChosenAccent(kit) == "0A84FF");

    CHECK(!ChooseAccent(kit, "blue", error));  // refused: the value stays
    CHECK(!ChooseAccent(kit, "#12345", error));
    CHECK(!ChooseAccent(kit, "1234567", error));
    CHECK(ChosenAccent(kit) == "0A84FF");

    CHECK(ChooseAccent(kit, "", error));  // back to the theme's
    CHECK(ReadFile(kit / "settings.txt").find("theme.accent") == std::string::npos);
    CHECK(ReadFile(kit / "settings.txt").find("theme.active = night") != std::string::npos);
    CHECK(!AccentPresets().empty() && AccentPresets().front().value == std::string("FA2D48"));
}

// Eight presets around the colour wheel, each a valid accent with a French name of its own.
TEST_CASE(UiRender_AccentPresetsAreSixDigitsAndTranslated) {
    CHECK(!AccentPresets().empty());
    for (const AccentPreset& preset : AccentPresets()) {
        CHECK(std::string(preset.value).size() == 6);
        CHECK(std::string(preset.value).find_first_not_of("0123456789ABCDEF") == std::string::npos);
        std::string_view french =
            ampify::i18n::Lookup(ampify::i18n::KitMessagesIn("fr"), preset.textKey).value_or(preset.textKey);
        CHECK(french != preset.textKey);
    }
}

TEST_CASE(UiRender_PlayerReplacesOnlyAMainWindowOnScreen) {
    CHECK(PlayerReplacesMain(PlayerMode::Replace, true, false));
    // Opened from the mini player: Apple keeps the main window minimized, and brings the mini player back on close.
    CHECK(!PlayerReplacesMain(PlayerMode::Replace, true, true));
    CHECK(!PlayerReplacesMain(PlayerMode::Replace, false, false));
    CHECK(!PlayerReplacesMain(PlayerMode::Window, true, false));
    CHECK(!PlayerReplacesMain(PlayerMode::Screen, true, false));
}

TEST_CASE(UiRender_AppleTweaksReadTheirValuesAndFallBackToApplesBehaviour) {
    Settings settings;
    AppleTweaks none = ReadAppleTweaks(settings);
    CHECK(none.player == PlayerMode::Window);  // what the Now Playing button did before the setting existed
    CHECK(!none.closeToTray);                   // closing quits, as Apple Music does
    CHECK(none.playerControls);                 // shuffle and repeat in the full-screen player
    CHECK(none.sharpArtwork);                   // a sharper cover where Apple's is stretched
    CHECK(none.textMarquee);                    // cut texts scroll under the pointer
    CHECK(!none.sidebarOnHover);                // the sidebar as Apple Music shows it
    CHECK(none.sidebarSelectionCrosses);        // its selection bar crosses the entries between
    CHECK(!none.topbarSearch);                  // the search field stays in the sidebar unless asked
    CHECK(none.lyricsFill);                     // word-by-word lyrics lit smoothly (issue #5)
    CHECK(none.lyricsSoftEdge);                 // with the iPhone app's soft edge
    CHECK(none.albumExpand);                    // a click on an album opens its track list in the grid (issue #7)
    CHECK(!none.albumColors);
    CHECK(!none.libraryStatusShown);  // under the pointer, as Apple shows it
    settings.Set("apple.libraryStatus", "Always");
    CHECK(ReadAppleTweaks(settings).libraryStatusShown);
    settings.Set("apple.libraryStatus", "hover");
    CHECK(none.playlistOrder.empty());  // Apple's order, by name
    settings.Set("apple.order.playlists", "Road trip|Chill||Gym");
    CHECK((ReadAppleTweaks(settings).playlistOrder == std::vector<std::string>{"Road trip", "Chill", "Gym"}));
    settings.Set("apple.order.playlists", "");

    settings.Set("apple.fullscreen", "replace");
    settings.Set("apple.close", "tray");
    settings.Set("apple.playerControls", "hidden");
    settings.Set("apple.artwork", "Apple");
    settings.Set("apple.marquee", "off");
    settings.Set("apple.sidebar", "Hover");
    settings.Set("apple.sidebarSelection", "Apple");
    settings.Set("apple.topbar", "Search");
    settings.Set("apple.lyricsFill", "Apple");
    settings.Set("apple.albumClick", "Expand");
    AppleTweaks set = ReadAppleTweaks(settings);
    CHECK(set.topbarSearch);
    CHECK(!set.lyricsFill);
    CHECK(!set.lyricsSoftEdge);
    CHECK(set.albumExpand);
    CHECK(!set.albumColors);
    CHECK(!set.playerControls);
    CHECK(!set.sharpArtwork);
    CHECK(!set.textMarquee);
    CHECK(set.sidebarOnHover);
    CHECK(!set.sidebarSelectionCrosses);
    CHECK(set.player == PlayerMode::Replace);
    CHECK(set.closeToTray);

    settings.Set("apple.fullscreen", "work-area");
    settings.Set("apple.close", "away");
    AppleTweaks odd = ReadAppleTweaks(settings);
    CHECK(odd.player == PlayerMode::Window);  // 1.3.3's "above the taskbar", now a button in the player
    CHECK(!odd.closeToTray);

    settings.Set("apple.albumClick", "Colors");  // the track list in the album's colours (issue #7)
    AppleTweaks colored = ReadAppleTweaks(settings);
    CHECK(colored.albumExpand);
    CHECK(colored.albumColors);

    settings.Set("apple.lyricsFill", "Soft");  // smooth, with the iPhone app's soft edge (issue #5)
    AppleTweaks soft = ReadAppleTweaks(settings);
    CHECK(soft.lyricsFill);
    CHECK(soft.lyricsSoftEdge);

    CHECK(none.sidebarWidth == 0);  // Apple's own width
    settings.Set("apple.sidebarWidth", "240");
    CHECK(ReadAppleTweaks(settings).sidebarWidth == 240);
    settings.Set("apple.sidebarWidth", "wide");
    CHECK(ReadAppleTweaks(settings).sidebarWidth == 0);
}

TEST_CASE(UiRender_KitUpdateInstallsOnItsOwnUnlessToldOtherwise) {
    Settings settings;
    CHECK(ReadKitUpdate(settings) == KitUpdate::Auto);
    settings.Set("kit_update", "Ask");
    CHECK(ReadKitUpdate(settings) == KitUpdate::Ask);
    settings.Set("kit_update", "off");
    CHECK(ReadKitUpdate(settings) == KitUpdate::Off);
    settings.Set("kit_update", "weekly");
    CHECK(ReadKitUpdate(settings) == KitUpdate::Auto);

    ampify::test::ScratchDir kit("kit-update");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::string error;
    CHECK(SetAppleTweak(kit, "kit_update", "ask", error));
    CHECK(!SetAppleTweak(kit, "kit_update", "weekly", error));
    TweakChoice choice = KitUpdateChoice(kit);
    CHECK(choice.key == "kit_update" && choice.value == "ask");
    CHECK(choice.options.size() == 3 && choice.options.front().first == "auto");
    CHECK(ReadFile(kit / "settings.txt").find("theme.active = night") != std::string::npos);
}

TEST_CASE(UiRender_TheGlassLevelIsChosenFromThreeValues) {
    ampify::test::ScratchDir kit("glass-choice");
    WriteFile(kit / "settings.txt", "theme.active = night\ntheme.glass = Balanced\n");
    TweakChoice choice = GlassChoice(kit);
    CHECK(choice.key == "theme.glass" && choice.value == "balanced");
    CHECK(choice.options.size() == 3 && choice.options.front().first == "full");

    std::string error;
    CHECK(SetAppleTweak(kit, "theme.glass", "eco", error));
    CHECK(!SetAppleTweak(kit, "theme.glass", "ultra", error));
    std::string text = ReadFile(kit / "settings.txt");
    CHECK(text.find("theme.glass = eco") != std::string::npos);
    CHECK(text.find("theme.active = night") != std::string::npos);

    WriteFile(kit / "settings.txt", "theme.active = night\n");
    CHECK(GlassChoice(kit).value == "full");

    // The playback bar's place, shown on the Look tab: as the theme plans by default, four places, and it saves.
    TweakChoice playbar = PlaybarChoice(kit);
    CHECK(playbar.key == "apple.playbar" && playbar.value == "theme" && playbar.options.size() == 4);
    CHECK(SetAppleTweak(kit, "apple.playbar", "centred", error));
    CHECK(PlaybarChoice(kit).value == "centred");
    CHECK(SidebarChoice(kit).key == "apple.sidebar" && SidebarChoice(kit).options.size() == 2);
    // The sidebar's selection beside it, on the Look tab: crossing the entries between by default.
    CHECK(SidebarSelectionChoice(kit).key == "apple.sidebarSelection" && SidebarSelectionChoice(kit).value == "cross");
}

// One home per setting: Fluent's accent leads to Ampify's accent row, which holds for every theme; the rest stays.
TEST_CASE(UiRender_ARepeatedSettingLeadsToItsHome) {
    const ampify::uirender::SettingHome* accent = ampify::uirender::HomeOf("theme", "fluent", "accent");
    CHECK(accent && accent->home == "theme.accent" && accent->noteKey == "home.accent");
    CHECK(!ampify::uirender::HomeOf("theme", "fluent", "material"));
    CHECK(!ampify::uirender::HomeOf("snippet", "fluent", "accent"));
}

TEST_CASE(UiRender_AmpifysEntryGoesInTheHeaderOnlyWhenChosen) {
    Settings settings;
    CHECK(!ReadEntryInHeader(settings));
    settings.Set("ampify.entry", "Header");
    CHECK(ReadEntryInHeader(settings));
    settings.Set("ampify.entry", "top");
    CHECK(!ReadEntryInHeader(settings));

    ampify::test::ScratchDir kit("entry-choice");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    CHECK(EntryChoice(kit).value == "sidebar");
    std::string error;
    CHECK(SetAppleTweak(kit, "ampify.entry", "header", error));
    CHECK(!SetAppleTweak(kit, "ampify.entry", "top", error));
    CHECK(EntryChoice(kit).value == "header");
}

TEST_CASE(UiRender_FreezeLogAndOrphanAgentAreOnUntilTurnedOff) {
    Settings settings;
    CHECK(ReadAppleTweaks(settings).freezeLog);
    CHECK(ampify::ChoiceOf(settings, "apple.orphanAgent") == "on");
    settings.Set("apple.watchdog", "off");
    settings.Set("apple.orphanAgent", "Off");
    CHECK(!ReadAppleTweaks(settings).freezeLog);
    CHECK(ampify::ChoiceOf(settings, "apple.orphanAgent") == "off");
    settings.Set("apple.watchdog", "maybe");
    CHECK(ReadAppleTweaks(settings).freezeLog);
}

TEST_CASE(UiRender_ResolvedAddressesListIpv4FirstOnlyWhenSomethingMoves) {
    using ampify::Ipv4FirstOrder;
    constexpr int v4 = ampify::kFamilyIpv4, v6 = ampify::kFamilyIpv6;
    CHECK((Ipv4FirstOrder({v6, v6, v4, v6, v4}) == std::vector<size_t>{2, 4, 0, 1, 3}));
    CHECK(!Ipv4FirstOrder({v4, v6, v6}));  // already first
    CHECK(!Ipv4FirstOrder({v4, v4}));
    CHECK(!Ipv4FirstOrder({v6, v6}));      // IPv6 only (NAT64): nothing to fall back to
    CHECK(!Ipv4FirstOrder({}));
    CHECK((Ipv4FirstOrder({v6, v4, v6}) == std::vector<size_t>{1, 0, 2}));
}

TEST_CASE(UiRender_TheNetworkFixIsOnUnlessSystemOrderIsChosen) {
    Settings settings;
    CHECK(ReadAppleTweaks(settings).ipv4First);
    settings.Set("apple.network", "System");
    CHECK(!ReadAppleTweaks(settings).ipv4First);
    settings.Set("apple.network", "whatever");
    CHECK(ReadAppleTweaks(settings).ipv4First);
}

TEST_CASE(UiRender_ProxyDetectionIsSkippedOnlyWhenChosen) {
    Settings settings;
    CHECK(!ReadAppleTweaks(settings).proxyNoAutodetect);
    settings.Set("apple.proxy", "No-Autodetect");
    CHECK(ReadAppleTweaks(settings).proxyNoAutodetect);
    settings.Set("apple.proxy", "off");
    CHECK(!ReadAppleTweaks(settings).proxyNoAutodetect);
    CHECK(AppleTweakValues("apple.proxy") == "system, no-autodetect");

    ampify::test::ScratchDir kit("proxy-choice");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::string error;
    CHECK(SetAppleTweak(kit, "apple.proxy", "no-autodetect", error));
    CHECK(!SetAppleTweak(kit, "apple.proxy", "direct", error));
}

TEST_CASE(UiRender_AppleTweaksAreWrittenOnlyWithAKnownValue) {
    ampify::test::ScratchDir kit("apple-tweaks");
    WriteFile(kit / "settings.txt", "theme.active = night\n");
    std::string error;
    CHECK(SetAppleTweak(kit, "apple.fullscreen", "screen", error));
    CHECK(SetAppleTweak(kit, "apple.close", "tray", error));
    std::string text = ReadFile(kit / "settings.txt");
    CHECK(text.find("apple.close = tray") != std::string::npos);
    CHECK(text.find("apple.fullscreen = screen") != std::string::npos);
    CHECK(text.find("theme.active = night") != std::string::npos);

    CHECK(!SetAppleTweak(kit, "theme.active", "screen", error));

    // Three sections: the behaviour (top bar, Ampify's entry, long texts, closing, the library), the full-screen player, and the
    // network and reliability fixes. The sidebar's selection went to the look, with the sidebar.
    auto keysOf = [&kit](TweakGroup group) {
        std::vector<std::string> keys;
        for (const TweakChoice& choice : AppleTweakChoices(kit, group)) keys.push_back(choice.key);
        return keys;
    };
    CHECK((keysOf(TweakGroup::Window) == std::vector<std::string>{"apple.topbar",
                                                                  "ampify.entry",
                                                                  "apple.marquee", "apple.close",
                                                                  "apple.albumClick", "apple.libraryStatus"}));
    CHECK((keysOf(TweakGroup::Player) ==
           std::vector<std::string>{"apple.fullscreen", "apple.playerControls", "apple.lyricsBefore",
                                    "apple.lyricsAfter", "apple.lyricsFill", "apple.lyricsEmphasis",
                                    "apple.artwork"}));
    CHECK((keysOf(TweakGroup::Reliability) ==
           std::vector<std::string>{"apple.network", "apple.proxy", "apple.orphanAgent", "apple.licenceFile",
                                    "apple.watchdog"}));
    auto allChoices = [&kit] {
        std::vector<TweakChoice> all;
        for (TweakGroup group : {TweakGroup::Window, TweakGroup::Player, TweakGroup::Reliability}) {
            std::vector<TweakChoice> part = AppleTweakChoices(kit, group);
            all.insert(all.end(), part.begin(), part.end());
        }
        return all;
    };
    std::vector<TweakChoice> choices = allChoices();
    auto card = [&choices](const std::string& key) {
        auto found = std::find_if(choices.begin(), choices.end(), [&](const TweakChoice& c) { return c.key == key; });
        return found == choices.end() ? TweakChoice{} : *found;
    };
    CHECK(card("apple.proxy").value == "system" && card("apple.proxy").options.size() == 2);  // off by default
    CHECK(card("apple.orphanAgent").value == "on");
    CHECK(card("apple.licenceFile").value == "on");
    CHECK(card("apple.watchdog").value == "on" && card("apple.watchdog").options.size() == 2);
    CHECK(card("apple.fullscreen").value == "screen" && card("apple.fullscreen").options.size() == 3);
    CHECK(card("apple.playerControls").value == "shown");
    // Every lyrics line by default, as Apple shows them, or 0 to 5 of them on each side of the sung one.
    CHECK(card("apple.lyricsBefore").value == "all" && card("apple.lyricsBefore").options.size() == 7);
    CHECK(card("apple.lyricsAfter").value == "all" && card("apple.lyricsAfter").options.size() == 7);
    CHECK(card("apple.lyricsFill").value == "soft" && card("apple.lyricsFill").options.size() == 3);
    // Apple's glow on long words, kept except on Chinese and Japanese lines (issue #16).
    CHECK(card("apple.lyricsEmphasis").value == "auto" && card("apple.lyricsEmphasis").options.size() == 3);
    CHECK(card("apple.albumClick").value == "expand" && card("apple.albumClick").options.size() == 3);
    CHECK(card("apple.artwork").value == "sharp");
    CHECK(card("apple.marquee").value == "hover");
    CHECK(SidebarChoice(kit).value == "open");  // on the Look tab, beside the playback bar
    CHECK(card("apple.topbar").value == "off" && card("apple.topbar").options.size() == 2);  // off by default
    CHECK(card("apple.close").value == "tray" && card("apple.close").options.size() == 2);
    CHECK(card("apple.network").value == "ipv4-first" && card("apple.network").options.size() == 2);

    CHECK(SetAppleTweak(kit, "apple.network", "system", error));
    CHECK(SetAppleTweak(kit, "apple.artwork", "apple", error));
    CHECK(SetAppleTweak(kit, "apple.marquee", "off", error));
    CHECK(!SetAppleTweak(kit, "apple.marquee", "always", error));
    CHECK(SetAppleTweak(kit, "apple.sidebar", "hover", error));
    CHECK(!SetAppleTweak(kit, "apple.sidebar", "hidden", error));
    CHECK(SetAppleTweak(kit, "apple.topbar", "search", error));
    CHECK(!SetAppleTweak(kit, "apple.topbar", "always", error));
    CHECK(SetAppleTweak(kit, "apple.lyricsBefore", "1", error));
    CHECK(SetAppleTweak(kit, "apple.lyricsAfter", "2", error));
    CHECK(!SetAppleTweak(kit, "apple.lyricsAfter", "6", error));
    CHECK(SetAppleTweak(kit, "apple.lyricsFill", "apple", error));
    CHECK(!SetAppleTweak(kit, "apple.lyricsFill", "fast", error));
    CHECK(SetAppleTweak(kit, "apple.lyricsEmphasis", "never", error));
    CHECK(!SetAppleTweak(kit, "apple.lyricsEmphasis", "off", error));
    CHECK(SetAppleTweak(kit, "apple.albumClick", "expand", error));
    CHECK(!SetAppleTweak(kit, "apple.albumClick", "open", error));
    choices = allChoices();
    {
        ampify::Settings saved;
        saved.Load((kit / "settings.txt").string());
        ampify::uirender::AppleTweaks read = ampify::uirender::ReadAppleTweaks(saved);
        CHECK(read.lyricsBefore == 1 && read.lyricsAfter == 2);
    }
    CHECK(card("apple.network").value == "system");
    CHECK(card("apple.artwork").value == "apple" && card("apple.marquee").value == "off");
    CHECK(SidebarChoice(kit).value == "hover");
    CHECK(card("apple.topbar").value == "search");
    CHECK(card("apple.lyricsFill").value == "apple");
}

TEST_CASE(UiRender_SvgIconKeepsViewBoxAndSafePaths) {
    SvgIcon icon = ParseSvgIcon(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M8 5v14l11-7z"/></svg>)");
    CHECK(icon.Usable());
    CHECK(icon.width == 24 && icon.height == 24);
    CHECK(icon.paths == std::vector<std::string>{"M8 5v14l11-7z"});

    SvgIcon two = ParseSvgIcon(R"(<svg viewBox='0,0,48,32'><path id="a" d='M0 0h4'/><path d="M1 1"/></svg>)");
    CHECK(two.width == 48 && two.height == 32);
    CHECK(two.paths.size() == 2);

    // Markup or quotes in the data are dropped, so nothing can reach the XAML text.
    SvgIcon hostile = ParseSvgIcon(R"(<svg><path d="M0 0' Fill='Red"/><path d="M0 0&lt;"/></svg>)");
    CHECK(!hostile.Usable());
    CHECK(hostile.width == 24);
    CHECK(!ParseSvgIcon("not an icon").Usable());

    CHECK(IsGlyphIcon("\xEE\x9D\xA8"));  // U+E768, Play in Segoe Fluent Icons
    CHECK(!IsGlyphIcon("<svg/>"));
    CHECK(!IsGlyphIcon(""));
}

TEST_CASE(UiRender_GlyphsHaveTheirAppleSymbol) {
    CHECK(AppleSymbolOf(0xE720) == 0x1002B0);  // Microphone
    CHECK(AppleSymbolOf(0xEC4A) == 0x10037E);  // the last one
    CHECK(AppleSymbolOf(0xE719) == 0);
    CHECK(AppleSymbolOf(0) == 0);
    CHECK(std::is_sorted(std::begin(kAppleSymbols), std::end(kAppleSymbols),
                         [](const AppleSymbol& a, const AppleSymbol& b) { return a.segoe < b.segoe; }));
}

TEST_CASE(UiRender_ColorsAndBackgroundsKeepTheAlphaFirst) {
    std::optional<Rgba> solid = ParseColor("#1E90FF");
    CHECK(solid && solid->a == 255 && solid->r == 0x1E && solid->g == 0x90 && solid->b == 0xFF);
    std::optional<Rgba> faded = ParseColor("#80ffffff");
    CHECK(faded && faded->a == 0x80 && faded->r == 0xFF);
    CHECK(!ParseColor("1E90FF"));
    CHECK(!ParseColor("#1E90F"));
    CHECK(!ParseColor("#GG90FF"));

    std::optional<Background> acrylic = ParseBackground("acrylic(#CC101010, 0.6)");
    CHECK(acrylic && acrylic->acrylic && !acrylic->themed && acrylic->color.a == 0xCC && acrylic->tintOpacity == 0.6);
    std::optional<Background> themed = ParseBackground("acrylic");
    CHECK(themed && themed->acrylic && themed->themed);
    std::optional<Background> tintOnly = ParseBackground("acrylic(#101010)");
    CHECK(tintOnly && tintOnly->tintOpacity == 0.6);
    std::optional<Background> color = ParseBackground("#FF000000");
    CHECK(color && !color->acrylic);
    CHECK(!ParseBackground("acrylic(#101010, 1.5)"));
    CHECK(!ParseBackground("acrylic(red)"));
    CHECK(!ParseBackground("blur"));
    std::optional<Background> accent = ParseBackground("accent");
    CHECK(accent && accent->accent && !accent->acrylic);

    std::optional<Background> gradient = ParseBackground("linear-gradient(#FF402020, #B3100808)");
    CHECK(gradient && gradient->gradient && !gradient->acrylic && gradient->color.r == 0x40 && gradient->end.a == 0xB3);
    CHECK(!ParseBackground("linear-gradient(#FF402020)"));
    CHECK(!ParseBackground("linear-gradient(#FF402020, red)"));
}

TEST_CASE(UiRender_PaddingReadsTopRightBottomLeft) {
    std::optional<Edges> four = ParsePadding(ampify::Json(std::string("1,2,3,4")));
    CHECK(four && four->top == 1 && four->right == 2 && four->bottom == 3 && four->left == 4);
    std::optional<Edges> one = ParsePadding(ampify::Json(16.0));
    CHECK(one && one->top == 16 && one->left == 16);
    CHECK(!ParsePadding(ampify::Json(std::string("1,2"))));
    CHECK(!ParsePadding(ampify::Json(std::string("1,2,3,x"))));
    CHECK(!ParsePadding(ampify::Json(-1.0)));
    CHECK(!ParsePadding(ampify::Json(true)));
}

TEST_CASE(UiRender_TransitionsNameTheirPropertiesAndDurations) {
    std::optional<Transitions> fade = ParseTransition("opacity 400ms");
    CHECK(fade && fade->opacityMs == 400.0 && !fade->scaleMs && !fade->translationMs);
    std::optional<Transitions> all = ParseTransition("all 300ms");
    CHECK(all && all->opacityMs == 300.0 && all->scaleMs == 300.0 && all->translationMs == 300.0);
    std::optional<Transitions> two = ParseTransition(" opacity 400ms , scale 0.25s ");
    CHECK(two && two->opacityMs == 400.0 && two->scaleMs == 250.0);
    std::optional<Transitions> none = ParseTransition("none");
    CHECK(none && !none->opacityMs && !none->scaleMs);
    CHECK(!ParseTransition("opacity"));
    CHECK(!ParseTransition("color 300ms"));
    CHECK(!ParseTransition("opacity 300"));
    CHECK(!ParseTransition("opacity -3ms"));
    CHECK(!ParseTransition("opacity 11s"));
    CHECK(!ParseTransition(""));
}

TEST_CASE(UiRender_AnEntranceNamesItsMoveItsLengthAndItsWait) {
    using Move = ampify::uirender::Entrance::Move;
    using ampify::uirender::ParseEnter;
    CHECK(ParseEnter("rise")->move == Move::Rise && ParseEnter("rise")->ms == 250 && ParseEnter("rise")->delayMs == 0);
    CHECK(ParseEnter("grow-up 700ms 0.14s")->move == Move::GrowUp);
    CHECK(ParseEnter("grow-up 700ms 0.14s")->ms == 700 && ParseEnter("grow-up 700ms 0.14s")->delayMs == 140);
    CHECK(ParseEnter("none")->move == Move::None);
    for (const char* wrong : {"", "spin", "fade 300", "fade 300ms 1ms 2ms", "fade 11s"}) CHECK(!ParseEnter(wrong));
}

TEST_CASE(UiRender_LayoutFollowsTheChildrenThatGrow) {
    CHECK(LayoutOf(Tree(R"({"type":"layer","children":[{"type":"image"},{"type":"text"}]})")) == Layout::Layer);
    CHECK(LayoutOf(Tree(R"({"type":"row","children":[{"type":"text"},{"type":"toggle"}]})")) == Layout::Pair);
    CHECK(LayoutOf(Tree(R"({"type":"row","children":[{"type":"text"}]})")) == Layout::Panel);
    CHECK(LayoutOf(Tree(R"({"type":"row","children":[{"type":"text","grow":true},{"type":"button"}]})")) == Layout::Grid);
    CHECK(LayoutOf(Tree(R"({"type":"stack","children":[{"type":"text"},{"type":"stack","grow":true}]})")) == Layout::Grid);
    CHECK(LayoutOf(Tree(R"({"type":"list","children":[{"type":"text","grow":true}]})")) == Layout::Panel);
    CHECK(LayoutOf(Tree(R"({"type":"card","children":[]})")) == Layout::Panel);
    CHECK(LayoutOf(Tree(R"({"type":"text"})")) == Layout::None);
}

TEST_CASE(UiRender_GridTabsAndMenusHaveTheirOwnLayouts) {
    CHECK(LayoutOf(Tree(R"({"type":"grid","columns":3,"children":[{"type":"text"}]})")) == Layout::Columns);
    CHECK(LayoutOf(Tree(R"({"type":"tabs","children":[{"type":"tab","label":"A"}]})")) == Layout::Panel);
    CHECK(LayoutOf(Tree(R"({"type":"menu","label":"More","children":[{"type":"item","label":"A"}]})")) == Layout::None);
}

TEST_CASE(UiRender_AGridHasAsManyColumnsAsAskedAndFillsRowByRow) {
    CHECK(GridColumns(Tree(R"({"type":"grid"})")) == 2);
    CHECK(GridColumns(Tree(R"({"type":"grid","columns":4})")) == 4);
    CHECK(GridColumns(Tree(R"({"type":"grid","columns":12})")) == 12);
    CHECK(GridColumns(Tree(R"({"type":"grid","columns":0})")) == 1);
    CHECK(GridColumns(Tree(R"({"type":"grid","columns":99})")) == 12);
    CHECK(GridColumns(Tree(R"({"type":"grid","columns":"x"})")) == 2);
    auto places = [](std::vector<int> spans, int columns) {
        std::string text;
        for (const auto& at : ampify::uirender::GridPlaces(spans, columns)) {
            text += std::to_string(at.row) + "," + std::to_string(at.column) + " ";
        }
        return text;
    };
    CHECK(places({1, 1, 1, 1, 1, 1}, 4) == "0,0 0,1 0,2 0,3 1,0 1,1 ");
    CHECK(places({1, 1}, 1) == "0,0 1,0 ");
    CHECK(places({1, 1}, 0) == "0,0 1,0 ");
    // One child twice as large: the next ones go beside it, then under it.
    CHECK(places({2, 1, 1, 1}, 3) == "0,0 0,2 1,2 2,0 ");
    CHECK(places({2, 1, 1}, 2) == "0,0 2,0 2,1 ");
    CHECK(places({2, 1}, 1) == "0,0 1,0 ");
    CHECK(places({1, 2, 1}, 2) == "0,0 1,0 0,1 ");
    CHECK(places({1, 3, 2}, 3) == "0,0 1,0 4,0 ");  // the cells left beside the first are free, those under them are not
}

TEST_CASE(UiRender_AGridShowsFewerColumnsInANarrowPlace) {
    CHECK(ampify::uirender::FittingColumns(1000, 3, 0, 8) == 3);     // no least width asked
    CHECK(ampify::uirender::FittingColumns(1000, 3, 300, 8) == 3);
    CHECK(ampify::uirender::FittingColumns(915, 3, 300, 8) == 2);    // three columns and two gaps want 916
    CHECK(ampify::uirender::FittingColumns(916, 3, 300, 8) == 3);
    CHECK(ampify::uirender::FittingColumns(120, 3, 300, 8) == 1);
    CHECK(ampify::uirender::FittingColumns(0, 3, 300, 8) == 3);      // not laid out yet
}

TEST_CASE(UiRender_TabsAndMenusHaveTheirButtonVariant) {
    CHECK(ButtonVariantOf(Tree(R"({"type":"tab","selected":true})")) == "primary");
    CHECK(ButtonVariantOf(Tree(R"({"type":"tab"})")) == "tertiary");
    CHECK(ButtonVariantOf(Tree(R"({"type":"menu","label":"More"})")) == "secondary");
    CHECK(ButtonVariantOf(Tree(R"({"type":"button"})")) == "secondary");
    CHECK(ButtonVariantOf(Tree(R"({"type":"button","variant":"primary"})")) == "primary");
}

TEST_CASE(UiRender_EachFullscreenSessionIsANewSurface) {
    ampify::UiModel model;
    std::uint64_t session = model.SetFullscreen("lyrics", Parse(R"({"type":"text","text":"a"})"), 0);
    SurfaceTracker tracker;
    SurfaceChanges first = tracker.Poll(model);
    CHECK(first.added.size() == 1);
    CHECK(first.added[0].kind == SurfaceKind::Fullscreen);
    CHECK(first.added[0].id == std::to_string(session));
    CHECK(first.added[0].key == "fullscreen|lyrics|" + std::to_string(session));
    CHECK(first.added[0].nodeId == "fullscreen-main");

    model.SetFullscreen("lyrics", Parse(R"({"type":"text","text":"b"})"), session);
    CHECK(tracker.Poll(model).changed.size() == 1);

    // Closed then opened again: the old surface goes and a new one comes, with the same node ids.
    model.CloseFullscreen("lyrics", session);
    model.SetFullscreen("lyrics", Parse(R"({"type":"text","text":"c"})"), 0);
    SurfaceChanges again = tracker.Poll(model);
    CHECK(again.removed.size() == 1 && again.added.size() == 1);
    CHECK(again.added.size() == 1 && again.added[0].key != first.added[0].key);
    CHECK(again.added.size() == 1 && again.added[0].nodeId == "fullscreen-main");
}

TEST_CASE(UiRender_ElementSettingsListWhatAnInstalledElementDeclaresWithItsValues) {
    ampify::test::ScratchDir kit("element-settings");
    WriteManifest(kit / "snippets" / "icons",
                  {.id = "icons", .name = "Icons", .kind = "snippet", .author = "x", .description = "d", .script = false,
                   .extra = R"("settings":[{"key":"shape","label":"Shape","type":"choice",)"
                   R"("options":["Round","Square"],"default":"Round"}])"});
    WriteFile(kit / "snippets" / "icons" / "user.css", "Page { opacity: 1; }\n");
    WriteFile(kit / "settings.txt", "snippets.icons.shape = Square\n");

    std::optional<ModEntry> icons = ElementSettings(kit, "snippet", "icons");
    CHECK(icons && icons->kind == ampify::ElementKind::Snippet && icons->settings.size() == 1);
    CHECK(icons && icons->values.size() == 1 && icons->values[0] == "Square");
    CHECK(!ElementSettings(kit, "snippet", "missing"));
    CHECK(!ElementSettings(kit, "theme", "icons"));
}

TEST_CASE(UiRender_ChangingAnElementSettingChecksItAgainstTheManifest) {
    ampify::test::ScratchDir kit("element-setting-change");
    WriteManifest(kit / "extensions" / "clock",
                  {.id = "clock", .name = "Clock", .author = "x", .description = "d", .extra = R"("settings":[)"
                   R"({"key":"size","label":"Size","type":"number","min":1,"max":10,"default":4},)"
                   R"({"key":"seconds","label":"Seconds","type":"toggle","default":false}])"});
    WriteFile(kit / "extensions" / "clock" / "main.js", "");
    std::string error;

    CHECK(ChangeElementSetting(kit, "extension", "clock", "size", "7", error));
    CHECK(ReadFile(kit / "settings.txt").find("extensions.clock.size = 7") != std::string::npos);
    CHECK(ReadFile(kit / "reload.txt").find("restart clock") != std::string::npos);
    CHECK(ChangeElementSetting(kit, "extension", "clock", "seconds", "on", error));
    CHECK(ReadFile(kit / "settings.txt").find("extensions.clock.seconds = true") != std::string::npos);

    CHECK(!ChangeElementSetting(kit, "extension", "clock", "size", "11", error));
    CHECK(error.find("size") != std::string::npos);
    CHECK(!ChangeElementSetting(kit, "extension", "clock", "seconds", "maybe", error));
    CHECK(!ChangeElementSetting(kit, "extension", "clock", "colour", "red", error));
    CHECK(!ChangeElementSetting(kit, "extension", "nothing", "size", "2", error));
    CHECK(ReadFile(kit / "settings.txt").find("extensions.clock.size = 7") != std::string::npos);
}

TEST_CASE(UiRender_ChangingSeveralElementValuesWritesAllOfThemOnceOrNone) {
    ampify::test::ScratchDir kit("element-values-change");
    WriteManifest(kit / "extensions" / "clock",
                  {.id = "clock", .name = "Clock", .author = "x", .description = "d", .extra = R"("settings":[)"
                   R"({"key":"size","label":"Size","type":"number","min":1,"max":10,"default":4},)"
                   R"({"key":"seconds","label":"Seconds","type":"toggle","default":false}])"});
    WriteFile(kit / "extensions" / "clock" / "main.js", "");
    std::string error;

    CHECK(ChangeElementValues(kit, "extension", "clock", {{"size", "7"}, {"seconds", "true"}}, error));
    std::string settings = ReadFile(kit / "settings.txt");
    CHECK(settings.find("extensions.clock.size = 7") != std::string::npos);
    CHECK(settings.find("extensions.clock.seconds = true") != std::string::npos);
    CHECK(ReadFile(kit / "reload.txt") == "restart clock\n");

    CHECK(!ChangeElementValues(kit, "extension", "clock", {{"size", "9"}, {"colour", "red"}}, error));
    CHECK(error.find("colour") != std::string::npos);
    CHECK(!ChangeElementValues(kit, "extension", "clock", {{"size", "11"}}, error));
    CHECK(ReadFile(kit / "settings.txt").find("extensions.clock.size = 7") != std::string::npos);
    CHECK(ReadFile(kit / "reload.txt") == "restart clock\n");
}

TEST_CASE(UiRender_UndoingAResetPutsBackOnlyWhatItTookOut) {
    ampify::test::ScratchDir kit("element-values-undo");
    WriteManifest(kit / "themes" / "glass",
                  {.id = "glass", .name = "Glass", .kind = "theme", .author = "x", .description = "d", .script = false,
                   .extra = R"("colors":"colors.ini","settings":[)"
                   R"({"key":"radius","label":"Radius","type":"number","min":0,"max":40,"default":24},)"
                   R"({"key":"grow","label":"Grow","type":"toggle","default":true}])"});
    WriteFile(kit / "themes" / "glass" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteFile(kit / "settings.txt", "theme.active = glass\nthemes.glass.radius = 36\n");
    std::string error;
    ElementValues before;

    CHECK(ResetElementValues(kit, "theme", "glass", {}, error, &before));
    CHECK(before == ElementValues({{"radius", "36"}, {"grow", std::nullopt}}));
    CHECK(PutBackElementValues(kit, "theme", "glass", before, error));

    const std::string text = ReadFile(kit / "settings.txt");
    CHECK(text.find("themes.glass.radius = 36") != std::string::npos);
    CHECK(text.find("themes.glass.grow") == std::string::npos);
}

TEST_CASE(UiRender_ResettingElementSettingsRemovesTheirKeysFromTheFile) {
    ampify::test::ScratchDir kit("element-values-reset");
    WriteManifest(kit / "themes" / "glass",
                  {.id = "glass", .name = "Glass", .kind = "theme", .author = "x", .description = "d", .script = false,
                   .extra = R"("colors":"colors.ini","settings":[)"
                   R"({"key":"radius","label":"Radius","type":"number","min":0,"max":40,"default":24},)"
                   R"({"key":"grow","label":"Grow","type":"toggle","default":true}])"});
    WriteFile(kit / "themes" / "glass" / "colors.ini", "[Base]\nmain = 000000\n");
    WriteFile(kit / "settings.txt", "theme.active = glass\nthemes.glass.radius = 36\nthemes.glass.grow = false\n");
    std::string error;

    bool one = ResetElementValues(kit, "theme", "glass", {"radius"}, error);
    std::string afterOne = ReadFile(kit / "settings.txt");
    bool all = ResetElementValues(kit, "theme", "glass", {}, error);
    std::string afterAll = ReadFile(kit / "settings.txt");

    CHECK(one && all);
    CHECK(afterOne.find("themes.glass.radius") == std::string::npos);
    CHECK(afterOne.find("themes.glass.grow = false") != std::string::npos);
    CHECK(afterAll.find("themes.glass.") == std::string::npos);
    CHECK(afterAll.find("theme.active = glass") != std::string::npos);
    std::optional<ModEntry> glass = ElementSettings(kit, "theme", "glass");
    CHECK(glass && glass->values == std::vector<std::string>({"24", "true"}));
    CHECK(!ResetElementValues(kit, "theme", "glass", {"colour"}, error));
    CHECK(error.find("colour") != std::string::npos);
}
