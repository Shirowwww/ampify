// What Ampify's settings page shows of a setting that has no effect with the others as they are (greyed out, with the
// reason, theme::ReadSettingReach), and the buttons that lead from one place on the page to a setting's one home.

#if defined(AMPIFY_WITH_XAML)

#include "look_tab.hpp"
#include "ui_service_detail.hpp"
#include "../xaml/xaml_ending.hpp"

#include "../../core/base/settings_catalog.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/theme/setting_reach.hpp"

namespace ampify::win::ui_service_detail {

namespace {

constexpr double kIdleOpacity = 0.45;
constexpr double kRevealRatio = 0.3;                            // the row a third of the way down the view
constexpr auto kRevealAfter = std::chrono::milliseconds(320);   // once the tab's slide has laid the row out
constexpr auto kLitFor = std::chrono::milliseconds(1400);       // the row stays lit that long, then fades
constexpr auto kFadeFor = std::chrono::milliseconds(400);       // the light fading in and out

std::string PlaceText(std::string_view place) {
    std::string lower = ToLowerAscii(place);
    if (lower == "bottom") return i18n::Text("reach.place.bottom");
    if (lower == "centred") return i18n::Text("reach.place.centred");
    return i18n::Text("reach.place.top");
}

// The line under a setting with no effect: the place of the bar, another setting of the element and its value, or
// the other settings together when no single one can be named.
std::string ReasonText(const theme::IdleReason& reason, const uirender::ModEntry* mod) {
    if (reason.key == "bar-position") return i18n::Text("reach.bar", {{"place", PlaceText(reason.value)}});
    if (mod && !reason.key.empty()) {
        auto spec = std::ranges::find(mod->settings, reason.key, &SettingSpec::key);
        if (spec != mod->settings.end()) {
            const std::string label = ShownSettingText(*mod, *spec).label;
            if (spec->type == SettingSpec::Type::Toggle) {
                return i18n::Text(reason.value == "true" ? "reach.on" : "reach.off", {{"setting", label}});
            }
            const std::string value =
                spec->type == SettingSpec::Type::Choice ? ShownOptionText(*mod, reason.value) : reason.value;
            return i18n::Text("reach.choice", {{"setting", label}, {"value", value}});
        }
    }
    return i18n::Text("reach.other");
}

// A control, or the controls of a panel (a slider and its reading), turned on or off.
void SetEnabled(const xaml::DependencyObject& element, bool enabled) {
    if (auto control = element.try_as<controls::Control>()) {
        control.IsEnabled(enabled);
        return;
    }
    if (auto panel = element.try_as<controls::Panel>()) {
        for (const xaml::UIElement& child : panel.Children()) SetEnabled(child, enabled);
    }
}

void ShowReach(const ReachParts& parts, const std::optional<std::string>& reason) {
    const bool idle = reason.has_value();
    if (parts.texts) motion::FadeTo(parts.texts, idle ? kIdleOpacity : 1.0, motion::kSwitch);
    if (parts.control) SetEnabled(parts.control, !idle);
    if (parts.reason) {
        parts.reason.Text(Wide(idle ? *reason : std::string()));
        parts.reason.Visibility(idle ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    }
}

std::optional<std::string> IdleText(const std::map<std::string, theme::IdleReason>* idle, const std::string& key,
                                    const uirender::ModEntry& mod) {
    if (!idle) return std::nullopt;
    auto found = idle->find(key);
    if (found == idle->end()) return std::nullopt;
    return ReasonText(found->second, &mod);
}

// Runs `work` once on this thread after `delay`. The timer holds itself until it has fired.
template <typename Work>
void After(std::chrono::milliseconds delay, Work work) {
    auto timer = std::make_shared<dispatching::DispatcherQueueTimer>(
        dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer());
    timer->Interval(delay);
    timer->IsRepeating(false);
    OnUiTick(*timer, [timer, work = std::move(work)](auto const&, auto const&) mutable {
        timer->Stop();
        auto held = std::move(timer);  // released at the end of this tick
        work();
    });
    timer->Start();
}

// Lights the row a moment, so the eye finds it once the page has scrolled to it.
void LightUp(const controls::StackPanel& row) {
    xaml::BrushTransition fade;
    fade.Duration(kFadeFor);
    row.BackgroundTransition(fade);
    row.CornerRadius(xaml::CornerRadius{6, 6, 6, 6});
    if (auto lit = ThemeResource(L"SubtleFillColorSecondaryBrush").try_as<media::Brush>()) row.Background(lit);
    // Fades to clear, then to no background, as rows are made (no hit area of its own). Not to the one read here: a
    // second click on the same button would read the light.
    After(kLitFor, [row]() { row.Background(media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0})); });
    After(kLitFor + kFadeFor, [row]() { row.Background(nullptr); });
}

}  // namespace

controls::TextBlock ReachLine(UiService::Shared& shared) {
    controls::TextBlock line = MakeText(L"", "caption", true, &shared.probe);
    line.Visibility(xaml::Visibility::Collapsed);
    line.TextWrapping(xaml::TextWrapping::WrapWholeWords);
    line.Margin(xaml::Thickness{0, 2, 0, 0});
    return line;
}

void RefreshReach(UiService::Shared& shared) {
    const theme::KitSettingReach reach = theme::ReadSettingReach(shared.kit);
    const std::string active = uirender::ActiveThemeId(shared.kit);
    for (const std::shared_ptr<SettingsCard>& card : shared.settingsCards) {
        const std::map<std::string, theme::IdleReason>* idle = nullptr;
        if (card->mod.kind == ElementKind::Theme && card->mod.id == active) idle = &reach.theme;
        if (card->mod.kind == ElementKind::Snippet) {
            auto found = reach.snippets.find(card->mod.id);
            if (found != reach.snippets.end()) idle = &found->second;
        }
        for (const auto& [key, parts] : card->reach) ShowReach(parts, IdleText(idle, key, card->mod));
    }
    if (auto room = shared.tweakReach.find(kSongRoomKey); room != shared.tweakReach.end()) {
        ShowReach(room->second, reach.songRoom ? std::optional(ReasonText(*reach.songRoom, nullptr)) : std::nullopt);
    }
    for (const auto& [key, idle] : {std::pair{kPanelGapKey, reach.panelGap}, std::pair{kPanelCornersKey, reach.panelCorners}}) {
        if (auto row = shared.tweakReach.find(key); row != shared.tweakReach.end()) {
            ShowReach(row->second, idle ? std::optional(ReasonText(*idle, nullptr)) : std::nullopt);
        }
    }
    if (shared.settingsNav && shared.settingsNav->look) shared.settingsNav->look->Refresh();
}

// The tab that holds the row of `key` comes up, the search emptied, then the page scrolls to the row and lights it.
void RevealSetting(UiService::Shared& shared, const std::string& key) {
    std::shared_ptr<SettingsNav> nav = shared.settingsNav;
    if (!nav) return;
    auto row = nav->rowOfKey.find(key);
    if (row == nav->rowOfKey.end()) return;
    auto group = std::ranges::find_if(nav->groups, [&](const SettingsNav::Group& candidate) {
        return std::ranges::find(candidate.rows, row->second) != candidate.rows.end();
    });
    if (group == nav->groups.end()) return;
    shared.settingsQuery.clear();
    if (nav->search) nav->search.Text(L"");
    shared.settingsTab = group->pane;
    ShowSettingsState(shared, *nav, true);
    auto unit = nav->rows[row->second].unit.try_as<controls::StackPanel>();
    if (!unit) return;
    After(kRevealAfter, [unit]() {
        xaml::BringIntoViewOptions options;
        options.VerticalAlignmentRatio(kRevealRatio);
        options.AnimationDesired(true);
        unit.StartBringIntoView(options);
        LightUp(unit);
    });
    shared.journal.Write("Settings: led to " + key + " on the Ampify page");
}

controls::Button GoToSetting(UiService::Shared& shared, const std::string& key) {
    controls::Button button;
    if (shared.probe.button) button.Style(shared.probe.button);
    button.Content(winrt::box_value(Wide(i18n::Text("home.go"))));
    button.VerticalAlignment(xaml::VerticalAlignment::Center);
    UiService::Shared* owner = &shared;
    button.Click([owner, key](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            RevealSetting(*owner, key);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return button;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
