// The panel of the first start (core/kit/whats_new.hpp): Apple Music's own look and a few themes as small windows, a
// large one beside them taking on the one under the pointer. None is installed yet: the one chosen is fetched from the
// catalog, then put on. More of them are one click away, in the Marketplace.

#if defined(AMPIFY_WITH_XAML)

#include "look_tab.hpp"
#include "whats_new_pictures.hpp"
#include "wide_dialog.hpp"

#include "../../core/base/settings.hpp"
#include "../../core/kit/kit_layout.hpp"
#include "../../core/theme/first_looks.hpp"
#include "../../core/ui/topbar.hpp"
#include "../system/win_common.hpp"
#include "../theme/dialog_fonts.hpp"
#include "../xaml/xaml_ending.hpp"
#include "ui_motion.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win::ui_service_detail {

namespace {

constexpr double kSceneWidth = 420;
constexpr double kPadding = 28;
constexpr double kNarrow = 760;       // under it the large scene goes
constexpr double kNarrowPanel = 460;  // the panel without it
constexpr double kLeastTile = 150;
constexpr double kScrollBarRoom = 16;

struct Welcome {
    std::vector<LookTab::Option> tiles;  // Apple Music's own, then FirstLooks()
    std::size_t chosen = 0;
    bool busy = false;
    std::shared_ptr<LookScene> scene;
    std::vector<std::shared_ptr<LookScene>> drawings;  // of the tiles
    controls::Grid root{nullptr};
    xaml::FrameworkElement aside{nullptr};
    controls::TextBlock line{nullptr};
    controls::Button go{nullptr}, more{nullptr};
};
using State = std::shared_ptr<Welcome>;

const theme::FirstLook* ThemeAt(std::size_t index) {
    return index == 0 || index > theme::FirstLooks().size() ? nullptr : &theme::FirstLooks()[index - 1];
}

theme::Look LookAt(const std::filesystem::path& kit, std::size_t index) {
    const bool dark = SystemUsesDarkMode();
    const theme::FirstLook* first = ThemeAt(index);
    return first ? first->For(dark) : theme::ReadLook(kit, Settings(), dark);
}

void Choose(Welcome& state, std::size_t index) {
    state.chosen = index;
    for (std::size_t at = 0; at < state.tiles.size(); at++) {
        const LookTab::Option& tile = state.tiles[at];
        motion::FadeTo(tile.ring, at == index ? 1.0 : 0.0, motion::kSwitch);
        automation::AutomationProperties::SetItemStatus(tile.button,
                                                        at == index ? Wide(i18n::Text("accent.chosen")) : winrt::hstring{});
    }
}

void SetBusy(Welcome& state, bool busy, const std::string& line) {
    state.busy = busy;
    state.go.IsEnabled(!busy);
    state.more.IsEnabled(!busy);
    for (const LookTab::Option& tile : state.tiles) tile.button.IsEnabled(!busy);
    state.line.Text(Wide(line));
}

// The theme is on this PC: settings.txt makes it the active one, and the theme service puts it on. What went wrong, if
// something did.
std::string PutOn(UiService::Shared& shared, const theme::FirstLook& first) {
    std::string error;
    const bool written = Settings::UpdateFile(shared.kit / kSettingsFile, [&](Settings& settings) {
        theme::Apply(settings, theme::FirstLookChange(settings, first, SystemUsesDarkMode()));
    }, error);
    shared.journal.Write(written ? "Welcome: " + std::string(first.theme) + " chosen"
                                 : "Welcome: settings.txt not written, " + error);
    return written ? std::string() : i18n::Text("settings.notSaved", {{"error", error}});
}

// Fetches the theme chosen and puts it on, then closes the panel. Apple Music's own look needs neither.
void Take(UiService::Shared& shared, const State& state, const controls::ContentDialog& dialog) {
    const theme::FirstLook* first = ThemeAt(state->chosen);
    if (!first) {
        dialog.Hide();
        return;
    }
    const std::string name(first->name);
    SetBusy(*state, true, i18n::Text("welcome.getting", {{"name", name}}));
    RunAmpifyForOutput({"install", std::string(first->theme), "--yes", "--kit-dir", PathToUtf8(shared.kit)},
                       [weak = std::weak_ptr(state), owner = shared.weak_from_this(), shown = winrt::make_weak(dialog), first,
                        name, queue = dispatching::DispatcherQueue::GetForCurrentThread()](int code, const std::string& text) {
        TryEnqueueUi(queue, [weak, owner, shown, first, name, code, text] {
            SharedPtr live = owner.lock();
            if (!live) return;
            if (code != 0) live->journal.Write("Welcome: " + name + " not installed: " + text);
            // Closed while it came: what was asked for is put on all the same.
            const std::string problem = code == 0 ? PutOn(*live, *first) : i18n::Text("welcome.failed", {{"name", name}});
            const bool done = problem.empty();
            if (auto panel = shown.get(); done && panel) panel.Hide();
            if (auto state = weak.lock(); state && !done && state->line) {
                SetBusy(*state, false, problem);
            }
        });
    });
}

LookTab::Option BuildTile(const State& state, const std::filesystem::path& kit, std::size_t index) {
    const theme::FirstLook* first = ThemeAt(index);
    const std::string name = first ? std::string(first->name) : i18n::Text("look.none");
    std::shared_ptr<LookScene> drawing = TileScene();
    drawing->Show(LookAt(kit, index));
    state->drawings.push_back(drawing);
    LookTab::Option tile = MakeTile("Welcome" + std::to_string(index), name, name, SceneTile(drawing), false);
    const std::weak_ptr<Welcome> weak = state;
    auto show = [weak, kit](std::size_t which) {
        Guarded([&] {
            if (auto live = weak.lock(); live && live->scene) live->scene->Show(LookAt(kit, which));
        });
    };
    auto back = [weak, show](auto&&, auto&&) noexcept {
        if (auto live = weak.lock()) show(live->chosen);
    };
    tile.button.PointerEntered([show, index](auto&&, auto&&) noexcept { show(index); });
    tile.button.GotFocus([show, index](auto&&, auto&&) noexcept { show(index); });
    tile.button.PointerExited(back);
    tile.button.LostFocus(back);
    tile.button.Click([weak, show, index](auto&&, auto&&) noexcept {
        Guarded([&] {
            auto live = weak.lock();
            if (!live || live->busy) return;
            Choose(*live, index);
            live->line.Text(L"");
            show(index);
        });
    });
    return tile;
}

controls::StackPanel BuildHead() {
    controls::StackPanel head;
    head.Spacing(4);
    head.Margin(xaml::Thickness{0, 0, 0, 20});
    controls::TextBlock title = PanelText(i18n::Text("welcome.title"), 26, 700, false);
    automation::AutomationProperties::SetHeadingLevel(title, automation::Peers::AutomationHeadingLevel::Level1);
    head.Children().Append(title);
    head.Children().Append(PanelText(i18n::Text("welcome.text"), 14, 400, true));
    return head;
}

// The large scene, then the tiles, which scroll on their own in a short window: the scene stays in sight, smaller.
controls::Grid BuildLooks(const State& state, const std::filesystem::path& kit) {
    controls::Grid looks = TwoColumns(kSceneWidth);
    looks.ColumnSpacing(24);
    state->scene = std::make_shared<LookScene>(kSceneWidth);
    state->scene->Show(LookAt(kit, 0));
    controls::Viewbox large;
    large.StretchDirection(controls::StretchDirection::DownOnly);
    large.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    large.Child(state->scene->Root());
    state->aside = large;
    state->aside.VerticalAlignment(xaml::VerticalAlignment::Top);
    state->aside.Margin(xaml::Thickness{0, 4, 0, 0});  // level with the pictures of the tiles, inside their rings
    automation::AutomationProperties::SetAccessibilityView(state->aside, automation::Peers::AccessibilityView::Raw);
    looks.Children().Append(state->aside);

    std::vector<xaml::FrameworkElement> cells;
    for (std::size_t index = 0; index <= theme::FirstLooks().size(); index++) {
        state->tiles.push_back(BuildTile(state, kit, index));
        cells.push_back(state->tiles.back().button);
    }
    controls::Grid tiles = MakeCells(cells, 2, kLeastTile, 6);
    controls::ScrollViewer list;
    list.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
    list.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    // The scroll bar stands in the panel's padding, not over the tiles.
    tiles.Margin(xaml::Thickness{0, 0, kScrollBarRoom, 0});
    list.Margin(xaml::Thickness{0, 0, -kScrollBarRoom, 0});
    list.Content(tiles);
    controls::Grid::SetColumn(list, 1);
    looks.Children().Append(list);
    return looks;
}

controls::Grid BuildFoot(UiService::Shared& shared, const State& state, const controls::ContentDialog& dialog) {
    controls::Grid foot;
    foot.ColumnSpacing(16);
    foot.Margin(xaml::Thickness{0, 16, 0, 0});
    for (xaml::GridUnitType unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1, unit});
        foot.ColumnDefinitions().Append(column);
    }
    state->more = QuietButton(i18n::Text("look.moreThemes"));
    Name(state->more, "AMPIFY_WelcomeMore", i18n::Text("look.moreThemes"));
    state->more.Click([owner = &shared, shown = winrt::make_weak(dialog)](auto&&, auto&&) noexcept {
        Guarded([&] {
            if (auto panel = shown.get()) panel.Hide();
            OpenMarketplace(*owner);
        });
    });
    state->line = PanelText("", 13, 400, true);
    state->line.VerticalAlignment(xaml::VerticalAlignment::Center);
    state->line.TextAlignment(xaml::TextAlignment::Right);
    automation::AutomationProperties::SetLiveSetting(state->line, automation::Peers::AutomationLiveSetting::Polite);
    controls::Grid::SetColumn(state->line, 1);
    state->go = controls::Button();
    MakeAccentButton(state->go);
    state->go.FontFamily(TextFont());
    state->go.Content(winrt::box_value(Wide(i18n::Text("whatsNew.go"))));
    state->go.Padding(xaml::Thickness{20, 8, 20, 8});
    state->go.VerticalAlignment(xaml::VerticalAlignment::Center);
    Name(state->go, "AMPIFY_WelcomeGo", i18n::Text("whatsNew.go"));
    state->go.Click([owner = &shared, weak = std::weak_ptr(state), shown = winrt::make_weak(dialog)](auto&&, auto&&) noexcept {
        Guarded([&] {
            auto live = weak.lock();
            auto panel = shown.get();
            if (live && panel && !live->busy) Take(*owner, live, panel);
        });
    });
    controls::Grid::SetColumn(state->go, 2);
    foot.Children().Append(state->more);
    foot.Children().Append(state->line);
    foot.Children().Append(state->go);
    return foot;
}

void Fit(const Welcome& state, const xaml::XamlRoot& window) {
    if (!window || !state.root) return;
    const auto size = window.Size();
    const double width = size.Width - 2 * kPanelWindowMargin;
    const bool narrow = width < kNarrow;
    state.aside.Visibility(narrow ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    auto looks = state.aside.Parent().try_as<controls::Grid>();
    if (looks) {
        looks.ColumnDefinitions().GetAt(0).Width(xaml::GridLength{narrow ? 0 : kSceneWidth, xaml::GridUnitType::Pixel});
        looks.ColumnSpacing(narrow ? 0 : 24);
    }
    state.root.Width(std::max(1.0, std::min(narrow ? kNarrowPanel : kPanelWidth, width)));
    state.root.MaxHeight(std::max(1.0, size.Height - 2 * kTopbarHeight - kPanelWindowMargin));
}

}  // namespace

controls::ContentDialog MakeWelcomeDialog(UiService::Shared& shared, const std::string& name, const xaml::XamlRoot& window) {
    controls::ContentDialog dialog;
    if (auto style = ThemeResource(L"DefaultContentDialogStyle").try_as<xaml::Style>()) dialog.Style(style);
    WidenDialog(dialog);
    dialog.XamlRoot(window);
    Name(dialog, name, i18n::Text("welcome.title"));

    auto state = std::make_shared<Welcome>();
    state->root = controls::Grid();
    state->root.Padding(xaml::Thickness{kPadding, kPadding - 4, kPadding, kPadding - 8});
    for (xaml::GridUnitType unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
        controls::RowDefinition row;
        row.Height(xaml::GridLength{1, unit});
        state->root.RowDefinitions().Append(row);
    }
    controls::Grid looks = BuildLooks(state, shared.kit);
    controls::Grid::SetRow(looks, 1);
    controls::Grid foot = BuildFoot(shared, state, dialog);
    controls::Grid::SetRow(foot, 2);
    state->root.Children().Append(BuildHead());
    state->root.Children().Append(looks);
    state->root.Children().Append(foot);
    Choose(*state, 0);
    dialog.Content(state->root);
    Fit(*state, window);

    dialog.Opened([](controls::ContentDialog const& sender, auto&&) noexcept {
        Guarded([&] { GiveDialogButtonsTextFont(sender); });
    });
    dialog.SizeChanged([weak = std::weak_ptr(state)](IInspectable const& sender, auto&&) noexcept {
        Guarded([&] {
            auto live = weak.lock();
            if (auto shown = sender.try_as<controls::ContentDialog>(); live && shown) Fit(*live, shown.XamlRoot());
        });
    });
    // Holds the state until then, and empties it: its controls hold their handlers.
    dialog.Closed([state](auto&&, auto&&) noexcept { Guarded([&] { *state = Welcome{}; }); });
    return dialog;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
