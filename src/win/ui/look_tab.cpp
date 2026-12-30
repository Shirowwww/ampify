#if defined(AMPIFY_WITH_XAML)

#include "look_tab.hpp"

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>

#include "../../core/base/settings_catalog.hpp"
#include "../../core/kit/kit_layout.hpp"
#include "../system/win_common.hpp"
#include "../xaml/xaml_ending.hpp"
#include "ui_motion.hpp"

namespace ampify::win::ui_service_detail {

namespace {

namespace comp = winrt::Microsoft::UI::Composition;
namespace hosting = winrt::Microsoft::UI::Xaml::Hosting;

constexpr double kSceneWidth = 340;
constexpr double kColumnGap = 28;
constexpr double kWideFrom = 860;  // the page's width from which the scene stands beside the choices
constexpr double kTopRoom = 12;    // between the top of the view and the scene that follows it
constexpr auto kRingFade = std::chrono::milliseconds(200);
// Another theme or accent makes the window read its theme resources again, which holds the interface thread for up to
// half a second: written at the click, the ring and the scene waited behind it and jumped. They move first.
constexpr auto kWriteAfter = std::chrono::milliseconds(340);
constexpr auto kRestAfter = std::chrono::milliseconds(140);  // the way from one option to the next crosses a gap

dispatching::DispatcherQueueTimer Once(std::chrono::milliseconds delay) {
    auto timer = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    timer.Interval(delay);
    timer.IsRepeating(false);
    return timer;
}

// How far down its scroller's content `element` is laid out, whatever moves it on screen.
double TopIn(const xaml::UIElement& element, const xaml::DependencyObject& scroller) {
    double top = 0;
    for (xaml::DependencyObject node = element; node && node != scroller; node = media::VisualTreeHelper::GetParent(node)) {
        if (auto part = node.try_as<xaml::UIElement>()) top += part.ActualOffset().y;
    }
    return top;
}

controls::ScrollViewer ScrollerOf(const xaml::DependencyObject& element) {
    for (xaml::DependencyObject node = element; node; node = media::VisualTreeHelper::GetParent(node)) {
        if (auto scroller = node.try_as<controls::ScrollViewer>()) return scroller;
    }
    return nullptr;
}

struct Written {
    bool otherTheme = false;
    std::string error;
};

void FollowDisk(UiService::Shared& shared) {
    Settings disk;
    if (disk.Load(shared.kit / kSettingsFile)) shared.lookChanges.Follow(disk);
}

// Writes what was chosen and waits, if anything does.
Written WriteWaiting(UiService::Shared& shared) {
    FollowDisk(shared);
    const theme::SettingsChange change = shared.lookChanges.Take();
    if (change.empty()) return {};
    Written written;
    std::string before;
    std::string after;
    auto put = [&](Settings& settings) {
        before = ActiveThemeId(settings);
        theme::Apply(settings, change);
        after = ActiveThemeId(settings);
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.cardTheme = after;  // the page shows it already: it is not built again
    };
    if (Settings::UpdateFile(shared.kit / kSettingsFile, put, written.error)) {
        shared.lookChanges.Wrote(change);
        written.otherTheme = after != before;
        return written;
    }
    shared.journal.Write("Settings: the choice of the Look tab was not written: " + written.error);
    shared.lookChanges.Failed();
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.cardTheme = before;
    return written;
}

}  // namespace

LookTab::LookTab(UiService::Shared& shared, std::function<void()> themeChanged)
    : m_shared(shared), m_themeChanged(std::move(themeChanged)), m_scene(std::make_shared<LookScene>(kSceneWidth)),
      m_write(Once(kWriteAfter)), m_rest(Once(kRestAfter)) {
    const Written written = WriteWaiting(shared);  // chosen in the page this one replaces, before that page reads it
    BuildAside();
    if (!written.error.empty()) SayNotSaved(written.error);
}

void LookTab::BuildAside() {
    m_aside = controls::Grid();
    m_aside.VerticalAlignment(xaml::VerticalAlignment::Top);
    m_aside.RowSpacing(10);
    m_aside.ColumnSpacing(20);
    for (int index = 0; index < 2; index++) {
        controls::RowDefinition row;
        row.Height(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
        m_aside.RowDefinitions().Append(row);
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1.0, index == 0 ? xaml::GridUnitType::Auto : xaml::GridUnitType::Star});
        m_aside.ColumnDefinitions().Append(column);
    }
    controls::Border frame = MakeCardBorder(m_shared.probe);
    frame.Padding(xaml::Thickness{0, 0, 0, 0});
    frame.Margin(xaml::Thickness{0, 0, 0, 0});
    frame.Background(nullptr);
    frame.CornerRadius(xaml::CornerRadius{9, 9, 9, 9});
    frame.Child(m_scene->Root());
    m_aside.Children().Append(frame);

    m_under = controls::StackPanel();
    m_under.Spacing(8);
    controls::Grid line;
    line.MinHeight(32);
    line.ColumnSpacing(12);
    for (xaml::GridUnitType unit : {xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1.0, unit});
        line.ColumnDefinitions().Append(column);
    }
    m_caption = MakeText(L"", "bodyStrong", false, &m_shared.probe);
    m_caption.TextWrapping(xaml::TextWrapping::NoWrap);
    m_caption.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    m_caption.VerticalAlignment(xaml::VerticalAlignment::Center);
    line.Children().Append(m_caption);
    m_undoButton = controls::Button();
    if (m_shared.probe.button) m_undoButton.Style(m_shared.probe.button);
    m_undoButton.Content(MakeText(Wide(i18n::Text("look.undo")).c_str(), "body", false));
    m_undoButton.Opacity(0);
    m_undoButton.IsEnabled(false);
    Name(m_undoButton, "AMPIFY_LookUndo", i18n::Text("look.undo"));
    controls::Grid::SetColumn(m_undoButton, 1);
    line.Children().Append(m_undoButton);
    m_under.Children().Append(line);
    if (SystemUsesHighContrast()) {
        controls::TextBlock why = MakeText(Wide(i18n::Text("look.contrast")).c_str(), "caption", false, &m_shared.probe);
        why.TextWrapping(xaml::TextWrapping::Wrap);
        m_under.Children().Append(why);
    }
    m_problem = MakeText(L"", "caption", true, &m_shared.probe);
    m_problem.TextWrapping(xaml::TextWrapping::Wrap);
    m_problem.Visibility(xaml::Visibility::Collapsed);
    automation::AutomationProperties::SetLiveSetting(m_problem, automation::Peers::AutomationLiveSetting::Polite);
    m_under.Children().Append(m_problem);
    m_under.Children().Append(ViewBar());
    m_aside.Children().Append(m_under);
    Name(m_aside, "AMPIFY_LookScene", i18n::Text("look.scene"));
}

// Album, full screen, mini player: which of the three the scene draws.
xaml::FrameworkElement LookTab::ViewBar() {
    controls::StackPanel bar;
    bar.Orientation(controls::Orientation::Horizontal);
    bar.Spacing(4);
    const std::pair<LookScene::View, const char*> views[] = {{LookScene::View::Album, "look.view.album"},
                                                             {LookScene::View::FullScreen, "look.view.full"},
                                                             {LookScene::View::Mini, "look.view.mini"}};
    // Kept from one page to the next: a theme that turns the window light or dark has the page built again.
    static LookScene::View chosen = LookScene::View::Album;
    m_scene->Turn(chosen);
    auto lights = std::make_shared<std::vector<xaml::UIElement>>();
    for (const auto& [view, textKey] : views) {
        const std::string label = i18n::Text(textKey);
        controls::Button button = PlainButton();
        controls::Grid face;
        controls::Border light = LoadKitXaml(L"<Border " + std::wstring(KitXmlns()) +
                                             L" CornerRadius='6' Background='{ThemeResource SubtleFillColorSecondaryBrush}'/>")
                                     .try_as<controls::Border>();
        if (!light) light = controls::Border();
        light.Opacity(view == chosen ? 1 : 0);
        face.Children().Append(light);
        controls::TextBlock text = MakeText(Wide(label).c_str(), "body", false);
        text.Margin(xaml::Thickness{10, 5, 10, 6});
        face.Children().Append(text);
        button.Content(face);
        Name(button, "AMPIFY_LookView_" + std::string(textKey), label);
        button.Click([weak = m_scene->weak_from_this(), lights, view = view, index = lights->size()](
                         IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
            try {
                chosen = view;
                if (auto scene = weak.lock()) scene->Turn(view);
                for (std::size_t other = 0; other < lights->size(); other++) {
                    motion::FadeTo((*lights)[other], other == index ? 1.0 : 0.0, motion::kSwitch);
                }
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
        lights->push_back(light);
        bar.Children().Append(button);
    }
    return bar;
}

controls::Grid LookTab::Lay(const xaml::FrameworkElement& groups) {
    m_groups = groups;
    m_grid = controls::Grid();
    m_grid.RowSpacing(24);
    for (int index = 0; index < 2; index++) {
        controls::RowDefinition row;
        row.Height(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
        m_grid.RowDefinitions().Append(row);
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1.0, index == 0 ? xaml::GridUnitType::Star : xaml::GridUnitType::Auto});
        m_grid.ColumnDefinitions().Append(column);
    }
    m_grid.Children().Append(groups);
    m_grid.Children().Append(m_aside);
    Arrange(0);

    std::weak_ptr<LookTab> weak = weak_from_this();
    // A theme may keep its accent from its dark variant to its light one: the window's mode tells of that one.
    m_grid.ActualThemeChanged([weak](xaml::FrameworkElement const&, IInspectable const&) noexcept {
        try {
            if (auto tab = weak.lock()) tab->RefreshIfMoved();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    m_grid.SizeChanged([weak](IInspectable const&, xaml::SizeChangedEventArgs const& args) noexcept {
        try {
            auto tab = weak.lock();
            if (!tab) return;
            tab->Arrange(args.NewSize().Width);
            // What stands above the grid may still be laid out in this pass.
            TryEnqueueUi(dispatching::DispatcherQueue::GetForCurrentThread(), [weak]() noexcept {
                try {
                    if (auto live = weak.lock()) live->Place();
                } catch (...) {
                    // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    m_grid.Loaded([weak](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (auto tab = weak.lock()) tab->Follow();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    m_undoButton.Click([weak](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (auto tab = weak.lock()) tab->Undo();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    OnUiTick(m_write, [weak](auto const&, auto const&) noexcept {
        try {
            if (auto tab = weak.lock()) tab->Write();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    OnUiTick(m_rest, [weak](auto const&, auto const&) noexcept {
        try {
            if (auto tab = weak.lock()) tab->Preview({}, {});
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return m_grid;
}

void LookTab::Arrange(double width) {
    m_wide = width >= kWideFrom;
    m_grid.ColumnSpacing(m_wide ? kColumnGap : 0);
    controls::Grid::SetRow(m_aside, 0);
    controls::Grid::SetColumn(m_aside, m_wide ? 1 : 0);
    controls::Grid::SetRow(m_groups, m_wide ? 0 : 1);
    controls::Grid::SetRow(m_under, m_wide ? 1 : 0);
    controls::Grid::SetColumn(m_under, m_wide ? 0 : 1);
    m_under.MaxWidth(m_wide ? kSceneWidth : std::numeric_limits<double>::infinity());
}

// The scene rides on the scroller's own movement, on the compositor: it stays under the top of the view until the
// choices beside it end, without a frame's delay. The page moves to another scroller each time it is shown again.
void LookTab::Follow() {
    controls::ScrollViewer scroller = ScrollerOf(m_grid);
    if (scroller && scroller != m_scroller) {
        m_scroller = scroller;
        comp::Visual visual = hosting::ElementCompositionPreview::GetElementVisual(m_aside);
        comp::Compositor compositor = visual.Compositor();
        hosting::ElementCompositionPreview::SetIsTranslationEnabled(m_aside, true);
        m_place = compositor.CreatePropertySet();
        m_place.InsertScalar(L"Top", 0.0f);
        m_place.InsertScalar(L"Most", 0.0f);
        comp::ExpressionAnimation follow = compositor.CreateExpressionAnimation(
            L"Vector3(0, Clamp(-scroll.Translation.Y - place.Top, 0, place.Most), 0)");
        follow.SetReferenceParameter(L"place", m_place);
        follow.SetReferenceParameter(L"scroll",
                                     hosting::ElementCompositionPreview::GetScrollViewerManipulationPropertySet(scroller));
        visual.StartAnimation(L"Translation", follow);
    }
    Place();
}

void LookTab::Place() {
    if (!m_place || !m_scroller) return;
    const double room = m_wide ? std::max(0.0, m_groups.ActualHeight() - m_aside.ActualHeight()) : 0.0;
    m_place.InsertScalar(L"Top", static_cast<float>(TopIn(m_grid, m_scroller) - kTopRoom));
    m_place.InsertScalar(L"Most", static_cast<float>(room));
}

Settings LookTab::Now() const {
    Settings settings;
    settings.Load(m_shared.kit / kSettingsFile);
    theme::Apply(settings, m_shared.lookChanges.Waiting());
    return settings;
}

theme::Look LookTab::LookWith(const theme::SettingsChange& change) const {
    Settings settings = Now();
    theme::Apply(settings, change);
    return Reading()->Read(settings);
}

std::shared_ptr<theme::LookReader> LookTab::Reading() const {
    std::shared_ptr<theme::LookReader> reader = m_reader.lock();
    if (!reader) m_reader = reader = std::make_shared<theme::LookReader>(m_shared.kit, SystemUsesDarkMode(), LocalMinute());
    return reader;
}

void LookTab::Ask(const std::string& id, Question question) {
    for (std::size_t index = 0; index < question.options.size(); index++) Connect(question.options[index], id, index);
    m_questions[id] = std::move(question);
}

// The scene shows the option under the pointer or the keyboard, and a click takes it.
void LookTab::Connect(Option& option, const std::string& id, std::size_t index) {
    std::weak_ptr<LookTab> weak = weak_from_this();
    auto show = [weak, change = option.change, theme = option.theme, name = option.name, plain = !option.click]() noexcept {
        try {
            if (auto tab = weak.lock(); tab && plain) tab->Preview(tab->Meant(change, theme), name);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    auto leave = [weak]() noexcept {
        try {
            if (auto tab = weak.lock()) tab->Rest();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    option.button.PointerEntered([show](auto const&, auto const&) noexcept { show(); });
    option.button.PointerExited([leave](auto const&, auto const&) noexcept { leave(); });
    option.button.GotFocus([show](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {  // a click focuses too: the pointer has shown it already
            if (sender.as<controls::Control>().FocusState() == xaml::FocusState::Keyboard) show();
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    option.button.LostFocus([leave](auto const&, auto const&) noexcept { leave(); });
    option.button.Click([weak, id, index, change = option.change, theme = option.theme, name = option.name,
                         click = option.click](auto const&, auto const&) noexcept {
        try {
            auto tab = weak.lock();
            if (!tab) return;
            if (click) {
                click();
            } else if (!tab->IsChosen(id, index)) {  // a default the file does not name is no change either
                tab->Choose(tab->Meant(change, theme), name);
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

bool LookTab::IsChosen(const std::string& id, std::size_t index) const {
    const auto question = m_questions.find(id);
    return question != m_questions.end() && question->second.chosen && question->second.chosen(Now()) == index;
}

theme::SettingsChange LookTab::Meant(const theme::SettingsChange& change, const std::optional<std::string>& theme) const {
    return theme ? theme::ThemeChange(Now(), *theme) : change;
}

void LookTab::Preview(const theme::SettingsChange& change, const std::string& name) {
    m_rest.Stop();
    const theme::Look look = LookWith(change);
    if (change.empty()) m_current = look;
    m_scene->Show(look);
    std::string caption = name;
    if (caption.empty()) {
        const std::string active = ActiveThemeId(Now());
        caption = i18n::Text("look.none");
        if (auto themes = m_questions.find("theme"); !active.empty() && themes != m_questions.end()) {
            const auto& tiles = themes->second.options;
            const auto tile = std::ranges::find(tiles, std::optional(active), &Option::theme);
            if (tile != tiles.end()) caption = tile->name;
        }
    }
    m_caption.Text(Wide(caption));
}

void LookTab::Rest() {
    m_rest.Stop();
    m_rest.Start();
}

void LookTab::Choose(const theme::SettingsChange& change, const std::string& name) {
    FollowDisk(m_shared);  // before the choice: at its writing, a setting changed elsewhere since the last one would drop it
    const Settings now = Now();
    if (!theme::Changes(now, change)) return;
    m_shared.lookChanges.Choose(now, change);
    ShowTaken();
    if (!name.empty()) m_shared.journal.Write("Settings: \"" + name + "\" chosen in the Look tab");
}

void LookTab::ShowTaken() {
    m_write.Stop();
    m_problem.Visibility(xaml::Visibility::Collapsed);
    MarkChoices(Now());
    Preview({}, {});
    m_write.Start();
}

void LookTab::Undo() {
    FollowDisk(m_shared);
    if (m_shared.lookChanges.CanUndo()) m_shared.lookChanges.Undo();
    ShowTaken();
}

void LookTab::Write() {
    if (m_shared.lookChanges.Waiting().empty()) return;
    const Written written = WriteWaiting(m_shared);
    if (written.otherTheme && m_themeChanged) {
        m_themeChanged();  // refreshes the tab too
        return;
    }
    RefreshReach(m_shared);
    if (!written.error.empty()) SayNotSaved(written.error);
}

void LookTab::SayNotSaved(const std::string& error) {
    m_problem.Text(Wide(i18n::Text("settings.notSaved", {{"error", error}})));
    m_problem.Visibility(xaml::Visibility::Visible);
    if (auto peer = automation::Peers::FrameworkElementAutomationPeer::FromElement(m_problem)) {
        peer.RaiseAutomationEvent(automation::Peers::AutomationEvents::LiveRegionChanged);
    }
}

void LookTab::MarkChoices(const Settings& now) {
    for (auto& [id, question] : m_questions) {
        const std::size_t chosen = question.chosen ? question.chosen(now) : question.options.size();
        for (std::size_t index = 0; index < question.options.size(); index++) {
            const Option& option = question.options[index];
            if (option.ring) motion::FadeTo(option.ring, index == chosen ? 1.0 : 0.0, kRingFade);
            automation::AutomationProperties::SetItemStatus(
                option.button, index == chosen ? Wide(i18n::Text("accent.chosen")) : winrt::hstring{});
        }
    }
    const bool undo = m_shared.lookChanges.CanUndo();
    m_undoButton.IsEnabled(undo);
    motion::FadeTo(m_undoButton, undo ? 1.0 : 0.0, kRingFade);
}

void LookTab::Refresh() {
    const std::shared_ptr<theme::LookReader> reading = Reading();
    MarkChoices(Now());
    Preview({}, {});
    for (auto& [id, question] : m_questions) {
        for (const Option& option : question.options) {
            if (option.draw) option.draw(LookWith(Meant(option.change, option.theme)));
        }
    }
}

void LookTab::RefreshIfMoved() {
    const std::shared_ptr<theme::LookReader> reading = Reading();
    if (LookWith({}) != m_current) Refresh();
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
