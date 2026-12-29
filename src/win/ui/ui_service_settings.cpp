// Ampify's settings page (Settings > Ampify): its sections, the theme and accent choices, the Apple Music
// tweaks, and the Ampify row added at the top of Apple Music's settings.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"
#include "../xaml/xaml_ending.hpp"

#include "../../core/kit/kit_layout.hpp"
#include "../../core/kit/whats_new.hpp"
#include "release_facts.hpp"
#include "release_notes.hpp"
#include "ui_motion.hpp"
#include "../audio/output_stereo.hpp"

#include <winrt/Microsoft.UI.Xaml.Shapes.h>

namespace ampify::win::ui_service_detail {

namespace {

constexpr std::size_t kPageLimit = 4000;

constexpr double kAmpifyPageWidth = 1000;  // as wide as Apple's settings rows

constexpr char kAtmosLeveler[] = "atmos-leveler";
static_assert(IsBuiltInExtension(kAtmosLeveler), "AddSoundRows writes the row of an extension built into the kernel");

// The page's own tree, depth first, parents before children (4000 nodes at most).
void CollectPage(const xaml::DependencyObject& page, std::vector<ProbeNode>& nodes,
                 std::vector<xaml::DependencyObject>& objects) {
    std::vector<std::pair<xaml::DependencyObject, int>> stack{{page, -1}};
    while (!stack.empty() && nodes.size() < kPageLimit) {
        auto [node, parent] = stack.back();
        stack.pop_back();
        int index = static_cast<int>(nodes.size());
        nodes.push_back(Describe(node, parent));
        objects.push_back(node);
        int count = media::VisualTreeHelper::GetChildrenCount(node);
        for (int child = count - 1; child >= 0; child--) stack.push_back({media::VisualTreeHelper::GetChild(node, child), index});
    }
}

// Label and help on the left, the control on the right; `mark` (the "New" mark), when given, after the label. With
// `reach`, a line under the help says why the setting has no effect, when it has none (RefreshReach).
controls::Grid LabelledRow(UiService::Shared& shared, const std::string& label, const std::string& help,
                           const xaml::FrameworkElement& control, const xaml::FrameworkElement& mark = nullptr,
                           ReachParts* reach = nullptr) {
    controls::Grid row;
    row.ColumnSpacing(16);
    controls::ColumnDefinition text;
    text.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    controls::ColumnDefinition right;
    right.Width(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    row.ColumnDefinitions().Append(text);
    row.ColumnDefinitions().Append(right);
    controls::StackPanel titles;
    titles.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::TextBlock title = MakeText(Wide(label).c_str(), "body", false, &shared.probe);
    if (mark) {
        controls::StackPanel line;
        line.Orientation(controls::Orientation::Horizontal);
        line.Spacing(8);
        line.Children().Append(title);
        mark.VerticalAlignment(xaml::VerticalAlignment::Center);
        line.Children().Append(mark);
        titles.Children().Append(line);
    } else {
        titles.Children().Append(title);
    }
    titles.Children().Append(MakeText(Wide(help).c_str(), "caption", true, &shared.probe));
    if (reach) {
        controls::StackPanel texts;
        texts.VerticalAlignment(xaml::VerticalAlignment::Center);
        texts.Children().Append(titles);
        *reach = {titles, control, ReachLine(shared)};
        texts.Children().Append(reach->reason);
        row.Children().Append(texts);
    } else {
        row.Children().Append(titles);
    }
    control.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(control, 1);
    row.Children().Append(control);
    return row;
}

// One choice of the card as a menu row, written to settings.txt when it changes (uirender::SetAppleTweak).
xaml::FrameworkElement TweakRow(UiService::Shared& shared, const uirender::TweakChoice& choice) {
    UiService::Shared* owner = &shared;
    controls::ComboBox combo;
    if (shared.probe.comboBox) combo.Style(shared.probe.comboBox);
    combo.Width(kSettingControlWidth);
    auto values = std::make_shared<std::vector<std::string>>();
    for (const auto& [value, textKey] : choice.options) {
        values->push_back(value);
        combo.Items().Append(winrt::box_value(Wide(i18n::Text(textKey))));
    }
    auto chosen = std::find(values->begin(), values->end(), choice.value);
    combo.SelectedIndex(chosen == values->end() ? 0 : static_cast<int32_t>(chosen - values->begin()));
    Name(combo, "AMPIFY_Tweak_" + choice.key, i18n::Text(choice.labelKey));
    combo.SelectionChanged([owner, values, key = choice.key](IInspectable const& sender,
                                                             controls::SelectionChangedEventArgs const&) noexcept {
        try {
            int32_t index = sender.as<controls::ComboBox>().SelectedIndex();
            if (index < 0 || index >= static_cast<int32_t>(values->size())) return;
            std::string error;
            if (uirender::SetAppleTweak(owner->kit, key, (*values)[index], error)) {
                owner->journal.Write("Settings: " + key + " = " + (*values)[index] + " from the Ampify page");
                RefreshReach(*owner);  // the bar's place decides what the theme's settings and the song's room do
            } else {
                owner->journal.Write("Settings: could not change " + key + ": " + error);
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    controls::Border mark = NewMark(shared, choice.key);
    if (mark) {
        auto seen = SeenOnce(shared, mark, choice.key);
        combo.DropDownOpened([seen](auto const&, auto const&) noexcept { seen(); });
        combo.SelectionChanged([seen](auto const&, auto const&) noexcept { seen(); });
    }
    ReachParts reach;
    controls::Grid row = LabelledRow(shared, i18n::Text(choice.labelKey), i18n::Text(choice.helpKey), combo, mark, &reach);
    shared.tweakReach[choice.key] = reach;
    return row;
}

settings_panel::SettingText TextOf(const std::string& labelKey, const std::string& helpKey) {
    return {i18n::Text(labelKey), helpKey.empty() ? std::string() : i18n::Text(helpKey)};
}

// A row that leads to a setting whose one home is on another tab, for those who look for it here.
void AddLinkRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows, const std::string& label,
                const std::string& help, const std::string& key) {
    controls::Button go = GoToSetting(shared, key);
    Name(go, "AMPIFY_GoTo_" + key, i18n::Text("home.go") + " " + label);
    AddSettingsRow(nav, rows, LabelledRow(shared, label, help, go), {label, help});
}

// What Ampify changes in one part of Apple Music's own behaviour (uirender::AppleTweakChoices): one choice per row.
// The kernel reads settings.txt again within a second (UiService::Run), so a choice applies at once.
void AddAppleTweakRows(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows,
                       uirender::TweakGroup group) {
    for (const uirender::TweakChoice& choice : uirender::AppleTweakChoices(shared.kit, group)) {
        AddTweakRow(shared, nav, rows, choice);
    }
}

// A zip of the state and the logs with names, folders and music taken out (`ampify report`), opened in Explorer once
// written. The button says when it is done; the button is moved back to the interface thread before it is released.
xaml::FrameworkElement ReportRow(UiService::Shared& shared) {
    controls::Button report;
    if (shared.probe.button) report.Style(shared.probe.button);
    report.Content(winrt::box_value(Wide(i18n::Text("mods.report.run"))));
    report.VerticalAlignment(xaml::VerticalAlignment::Center);
    Name(report, "AMPIFY_ModsReport", i18n::Text("mods.report.run"));
    Journal* journal = &shared.journal;
    report.Click([journal](IInspectable const& sender, xaml::RoutedEventArgs const&) noexcept {
        try {
            controls::Button button = sender.as<controls::Button>();
            button.IsEnabled(false);
            button.Content(winrt::box_value(Wide(i18n::Text("mods.report.running"))));
            dispatching::DispatcherQueue queue = dispatching::DispatcherQueue::GetForCurrentThread();
            auto held = std::make_shared<controls::Button>(button);
            RunAmpifyInBackground({"report", "--dir"}, [queue, held, journal](int code) mutable {
                journal->Write("Settings: report exported from the Ampify page (code " + std::to_string(code) + ")");
                TryEnqueueUi(queue, [held = std::move(held), code]() noexcept {
                    try {
                        held->IsEnabled(true);
                        held->Content(winrt::box_value(Wide(i18n::Text(code == 0 ? "mods.report.done" : "mods.report.failed"))));
                    } catch (...) {
                        // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                    }
                });
            });
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return LabelledRow(shared, i18n::Text("mods.report"), i18n::Text("mods.reportHelp"), report);
}

// A button with Apple's look, or WinUI's accent button for the main action of a page.
controls::Button MakeButton(UiService::Shared& shared, const std::string& textKey, const std::string& name, bool primary) {
    controls::Button button;
    if ((!primary || !MakeAccentButton(button)) && shared.probe.button) button.Style(shared.probe.button);
    button.Content(winrt::box_value(Wide(i18n::Text(textKey))));
    button.VerticalAlignment(xaml::VerticalAlignment::Center);
    Name(button, name, i18n::Text(textKey));
    return button;
}

// One row per installed extension, its settings folded under it.
void AddExtensionRows(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, const controls::StackPanel& rows) {
    std::vector<uirender::ModEntry> mods = uirender::ListMods(shared.kit);
    if (mods.empty()) {
        AddSettingsRow(*nav, rows, MakeText(Wide(i18n::Text("mods.none")).c_str(), "caption", true, &shared.probe),
                       TextOf("mods.none", ""));
    }
    for (const uirender::ModEntry& mod : mods) {
        controls::StackPanel item;
        item.Spacing(4);
        item.Children().Append(ModRow(shared, mod));
        std::size_t row = AddSettingsRow(*nav, rows, item,
                                         {mod.NameIn(i18n::Language()), mod.DescriptionIn(i18n::Language())});
        if (!mod.settings.empty()) item.Children().Append(AddSettingsFold(shared, nav, row, mod, false));
    }
}

// The Atmos leveler is built into the kernel, so no manifest brings its row: it is written here, in words a beginner
// reads, and switched like an extension (uirender::SwitchMod).
void AddSoundRows(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows) {
    uirender::ModEntry leveler;
    leveler.id = kAtmosLeveler;
    leveler.name = i18n::Text("sound.leveler");
    leveler.description = i18n::Text("sound.levelerHelp");
    leveler.enabled = uirender::IsModOn(shared.kit, kAtmosLeveler);
    AddSettingsRow(nav, rows, ModRow(shared, leveler), {leveler.name, leveler.description});
}

// One row per audio output, by the name Windows gives it: Dolby Atmos on the headphones, stereo on the speakers.
void AddOutputRows(UiService::Shared& shared, SettingsNav& nav) {
    const std::vector<audio_hooks::AudioOutput> outputs = audio_hooks::AudioOutputs();
    if (outputs.empty()) return;
    controls::StackPanel rows = AddSettingsGroup(shared, nav, "Outputs", "sound.outputs", "sound.outputsHelp");
    for (const audio_hooks::AudioOutput& output : outputs) {
        AddTweakRow(shared, nav, rows, uirender::AtmosOutputChoice(shared.kit, output.key, output.name));
    }
}

xaml::FrameworkElement FolderRow(UiService::Shared& shared) {
    controls::Button open = MakeButton(shared, "mods.openFolder", "AMPIFY_ModsOpenFolder", false);
    std::filesystem::path kit = shared.kit;
    open.Click([kit](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            OpenKitFolder(kit);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return LabelledRow(shared, i18n::Text("mods.folder"), i18n::Text("mods.folderHelp"), open);
}

// Opens again the panel of the changes that the first start after the update showed. No row when the build
// carries none (a release whose section CHANGELOG.md does not have yet).
void AddWhatsNewRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows) {
    if (kReleaseNotes.empty()) return;
    controls::Button open = MakeButton(shared, "whatsNew.open", "AMPIFY_WhatsNew", false);
    UiModel* model = &shared.model;
    Journal* journal = &shared.journal;
    open.Click([model, journal, kit = shared.kit](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            if (OpenReleaseNotes(*model, kKitVersion, ReleaseNotesOf(kit))) {
                journal->Write("Settings: what's new opened from the Ampify page");
            }
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    std::string label = i18n::Text("whatsNew.row");
    std::string help = i18n::Text("whatsNew.rowHelp", {{"version", kKitVersion}});
    AddSettingsRow(nav, rows, LabelledRow(shared, label, help, open), {label, help});
}

}  // namespace

controls::Grid SettingsLabelledRow(UiService::Shared& shared, const std::string& label, const std::string& help,
                                   const xaml::FrameworkElement& control) {
    return LabelledRow(shared, label, help, control);
}

void AddTweakRow(UiService::Shared& shared, SettingsNav& nav, const controls::StackPanel& rows,
                 const uirender::TweakChoice& choice) {
    nav.rowOfKey[choice.key] = AddSettingsRow(nav, rows, TweakRow(shared, choice), TextOf(choice.labelKey, choice.helpKey));
}

controls::Border NewMark(UiService::Shared& shared, const std::string& key) {
    constexpr double kMarkTextSize = 11;
    Settings state;
    state.Load(shared.kit / kStateFile);
    if (!IsNewSetting(state, key, kKitVersion)) return nullptr;
    controls::Border mark;
    mark.CornerRadius(xaml::CornerRadius{4, 4, 4, 4});
    mark.Padding(xaml::Thickness{6, 1, 6, 1});
    if (auto fill = ThemeResource(L"AccentFillColorDefaultBrush").try_as<media::Brush>()) mark.Background(fill);
    controls::TextBlock text;
    text.Text(Wide(i18n::Text("whatsNew.badge")));
    text.FontSize(kMarkTextSize);
    text.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
    if (auto ink = ThemeResource(L"TextOnAccentFillColorPrimaryBrush").try_as<media::Brush>()) text.Foreground(ink);
    mark.Child(text);
    Name(mark, "AMPIFY_NewMark_" + key, i18n::Text("whatsNew.badge"));
    return mark;
}

// On screen, and for the next visits (state.txt).
std::function<void()> SeenOnce(UiService::Shared& shared, const controls::Border& mark, const std::string& key) {
    return [owner = &shared, mark, key]() noexcept {
        try {
            if (mark.Visibility() == xaml::Visibility::Collapsed) return;
            mark.Visibility(xaml::Visibility::Collapsed);
            std::string error;
            auto record = [&key](Settings& state) { MarkSettingSeen(state, key); };
            if (!Settings::UpdateFile(owner->kit / kStateFile, record, error)) {
                owner->journal.Write("Settings: state.txt not written, " + error);
            }
        } catch (...) {
            // Called from handlers inside Apple Music's XAML frame: nothing may escape it.
        }
    };
}

// As the sidebar's entry does (Ampify.ui.navigate): the page mounts anew and reads the kit again, or it opened empty
// after this page.
void OpenMarketplace(UiService::Shared& shared) {
    shared.model.Navigate(kMarketplaceId, "/marketplace");
    if (shared.sink) shared.sink(UiEvent{kMarketplaceId, 0, false, "/marketplace", dispatch::kPageShow});
    shared.journal.Write("Settings: Marketplace opened from the Ampify page");
}

// Ampify's settings page: a line on what Ampify is and the way to the Marketplace, then one section per subject.
controls::Grid BuildAmpifyPage(UiService::Shared& shared) {
    shared.settingsCards.clear();  // the page shown until now is replaced, its cards with it
    shared.tweakReach.clear();
    controls::StackPanel page;
    page.Spacing(20);
    page.Padding(xaml::Thickness{0, 0, 0, 24});
    Name(page, "AMPIFY_SettingsPage", "Ampify");

    controls::Grid intro;
    intro.ColumnSpacing(16);
    controls::ColumnDefinition text;
    text.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    controls::ColumnDefinition action;
    action.Width(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    intro.ColumnDefinitions().Append(text);
    intro.ColumnDefinitions().Append(action);
    controls::TextBlock line = MakeText(Wide(i18n::Text("mods.subtitle")).c_str(), "body", true, nullptr);
    line.VerticalAlignment(xaml::VerticalAlignment::Center);
    intro.Children().Append(line);
    controls::Button market = MakeButton(shared, "mods.openMarketplace", "AMPIFY_ModsOpenMarketplace", true);
    market.Click([owner = &shared](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            OpenMarketplace(*owner);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    controls::Grid::SetColumn(market, 1);
    intro.Children().Append(market);
    page.Children().Append(intro);

    // One tab per subject, what people change most first: the look, how Apple Music behaves, the full-screen player,
    // the sound and the extensions, then what works in the background and Ampify's own upkeep. The search looks
    // through all of them.
    auto nav = std::make_shared<SettingsNav>();
    shared.settingsNav = nav;
    AddLookPane(shared, nav);
    AddSettingsPane(shared, *nav, "section.behaviour");
    controls::StackPanel behaviour = AddSettingsGroup(shared, *nav, "Window", "", "");
    // Folding the sidebar is set with the look; people looked for it here too.
    AddLinkRow(shared, *nav, behaviour, i18n::Text("tweaks.sidebar"),
               i18n::Text("home.sidebar", {{"look", i18n::Text("mods.look")}}), kSidebarKey);
    AddAppleTweakRows(shared, *nav, behaviour, uirender::TweakGroup::Window);
    AddSettingsPane(shared, *nav, "section.fullScreen");
    AddAppleTweakRows(shared, *nav, AddSettingsGroup(shared, *nav, "Player", "", ""), uirender::TweakGroup::Player);
    AddSettingsPane(shared, *nav, "section.soundExtensions");
    AddSoundRows(shared, *nav, AddSettingsGroup(shared, *nav, "Sound", "sound.title", ""));
    AddOutputRows(shared, *nav);
    AddExtensionRows(shared, nav, AddSettingsGroup(shared, *nav, "Extensions", "mods.extensions", "mods.extensionsHelp"));
    AddSettingsPane(shared, *nav, "section.advanced");
    AddAppleTweakRows(shared, *nav,
                      AddSettingsGroup(shared, *nav, "Reliability", "section.reliability", "section.reliabilityHelp"),
                      uirender::TweakGroup::Reliability);
    controls::StackPanel helpRows = AddSettingsGroup(shared, *nav, "Help", "mods.help", "");
    AddWhatsNewRow(shared, *nav, helpRows);
    AddTweakRow(shared, *nav, helpRows, uirender::KitUpdateChoice(shared.kit));
    AddBackupRow(shared, *nav, helpRows);
    AddSettingsRow(*nav, helpRows, FolderRow(shared), TextOf("mods.folder", "mods.folderHelp"));
    AddSettingsRow(*nav, helpRows, ReportRow(shared), TextOf("mods.report", "mods.reportHelp"));

    page.Children().Append(SettingsNavBar(shared, nav));
    page.Children().Append(SettingsPanes(shared, nav));
    RefreshReach(shared);

    // On the left and as wide as there is room for, whatever it shows: sized to its rows, it narrowed with a search.
    controls::Grid column;
    controls::ColumnDefinition width;
    width.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    width.MaxWidth(kAmpifyPageWidth);
    column.ColumnDefinitions().Append(width);
    column.Children().Append(page);
    return column;
}

namespace {

// Copies the look of Apple's controls from Settings > Playback (switches, menus, buttons, texts) once that page was
// seen, so the Ampify page reads like Apple's settings. Nothing is added to Apple's page. False until its rows are
// laid out, a few layout passes after Loaded.
bool CaptureSettingsStyle(UiService::Shared& shared, const xaml::FrameworkElement& page) {
    StyleProbe probe;
    CaptureStyleProbe(page, probe, apple_ui::kPlaybackSettingsPage);
    if (probe.Found() == 0) return false;
    shared.probe = probe;
    shared.Once("settings-style", "Settings: the look of Apple's settings copied from the Playback page (" +
                                      std::to_string(probe.Found()) + " native style value(s))");
    return true;
}

}  // namespace

void WatchSettingsPage(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context) {
    if (context->role == WindowRole::Main) {  // Ampify's page is there: the mini player took the news and dropped it
        std::lock_guard<std::mutex> lock(shared.mutex);
        if (shared.cardStale) context->ampifyPageStale = true;
        shared.cardStale = false;
    }
    xaml::FrameworkElement page = context->foundSettings.get();
    xaml::FrameworkElement current = context->settingsPage.get();
    if (page != current) {
        if (current) {
            try {
                current.LayoutUpdated(context->settingsLayout);
            } catch (...) {
                // The old page is gone: its handler went with it.
            }
        }
        context->settingsPage = page ? winrt::make_weak(page) : winrt::weak_ref<xaml::FrameworkElement>{};
        context->settingsMounted = false;
        if (page) {
            WeakShared weakShared = shared.weak_from_this();
            WeakContext weakContext = context;
            std::uint64_t revision = context->rootRevision.load();
            // LayoutUpdated until the page is mounted: its rows appear a few layout passes after Loaded.
            context->settingsLayout = page.LayoutUpdated([weakShared, weakContext, revision](IInspectable const&,
                                                                                            IInspectable const&) noexcept {
                try {
                    auto live = weakContext.lock();
                    if (live && !live->settingsMounted && live->ticket.OnLayout(NowMs())) {
                        Wake(weakShared, weakContext, revision, false);
                    }
                } catch (...) {
                    // A handler runs inside Apple Music's XAML frame: nothing may escape it.
                }
            });
            context->ticket.ArmLayout(NowMs());
            context->settingsSeenMs = NowMs();
            shared.journal.Write("Settings: PlaybackSettingsPage seen, waiting for it to load");
        }
    }
    if (page && !context->settingsMounted && page.IsLoaded()) {
        if (CaptureSettingsStyle(shared, page)) {
            context->settingsMounted = true;
            context->ticket.StopLayout();
        }
    }
}

namespace {

// Ampify's logo, the puzzle piece of the sidebar entry (apps/marketplace/main.js).
constexpr char kAmpifyIcon[] =
    "<svg viewBox=\"0 0 64 64\"><path d=\"M12.3 13L19 13C21.5 13 22.25 11.25 20.75 9.25C17.75 5 20.5 .75 26 .75"
    "C31.5 .75 34.25 5 31.25 9.25C29.75 11.25 30.5 13 33 13L39.7 13A11.3 11.3 0 0 1 51 24.3L51 31C51 33.5 52.75 34.25"
    " 54.75 32.75C59 29.75 63.25 32.5 63.25 38C63.25 43.5 59 46.25 54.75 43.25C52.75 41.75 51 42.5 51 45L51 51.7"
    "A11.3 11.3 0 0 1 39.7 63L12.3 63A11.3 11.3 0 0 1 1 51.7L1 24.3A11.3 11.3 0 0 1 12.3 13Z\"/></svg>";

// The index of the node named `name` (the title of one of Apple's rows, such as "PlaybackNavigationViewItem").
std::optional<int> FindNamed(const std::vector<ProbeNode>& nodes, std::string_view name) {
    for (std::size_t index = 0; index < nodes.size(); index++) {
        if (nodes[index].name == name) return static_cast<int>(index);
    }
    return std::nullopt;
}

// The Button of Apple's row whose title is the node at `title`.
controls::Button RowOf(const std::vector<ProbeNode>& nodes, const std::vector<xaml::DependencyObject>& objects,
                       std::optional<int> title) {
    if (!title) return nullptr;
    for (int parent = nodes[*title].parent; parent >= 0; parent = nodes[parent].parent) {
        if (auto button = objects[parent].try_as<controls::Button>()) return button;
    }
    return nullptr;
}

// A TextBlock that reads like `model`, Apple's title or description of a row.
controls::TextBlock TextLike(const controls::TextBlock& model, const std::string& text) {
    controls::TextBlock block;
    block.Text(Wide(text));
    block.TextWrapping(xaml::TextWrapping::WrapWholeWords);
    if (!model) return block;
    block.FontFamily(model.FontFamily());
    block.FontSize(model.FontSize());
    block.FontWeight(model.FontWeight());
    block.Foreground(model.Foreground());
    block.Opacity(model.Opacity());  // Apple dims its descriptions by opacity (0.6), not by their brush
    block.CharacterSpacing(model.CharacterSpacing());
    block.Margin(model.Margin());
    return block;
}

// A row like Playback's (Apple's style, so the chevron, the hover and the press come with it). A click opens Ampify's
// own settings page over Settings, as Apple's rows open theirs; Apple's back arrow or the page's own trail closes it.
controls::Button BuildSettingsEntry(UiService::Shared& shared, const controls::Button& playback,
                                    const controls::TextBlock& titleModel, const controls::TextBlock& textModel) {
    controls::Grid content;
    controls::ColumnDefinition iconColumn;
    iconColumn.Width(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    controls::ColumnDefinition textColumn;
    textColumn.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    content.ColumnDefinitions().Append(iconColumn);
    content.ColumnDefinitions().Append(textColumn);
    xaml::FrameworkElement icon = MakeIconElement(kAmpifyIcon, 16, L"TextFillColorPrimaryBrush");
    if (icon) {
        // Lines the icon and the title up with Apple's rows (icon centred 16 px in, title 48 px in).
        icon.Margin(xaml::Thickness{8, 0, 24, 0});
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        content.Children().Append(icon);
    }
    controls::StackPanel texts;
    texts.Padding(xaml::Thickness{0, 12, 0, 12});
    texts.Children().Append(TextLike(titleModel, "Ampify"));
    texts.Children().Append(TextLike(textModel, i18n::Text("settings.entryHelp")));
    controls::Grid::SetColumn(texts, 1);
    content.Children().Append(texts);

    controls::Button entry;
    entry.Style(playback.Style());
    entry.Margin(playback.Margin());
    entry.Padding(playback.Padding());
    entry.HorizontalAlignment(playback.HorizontalAlignment());
    entry.HorizontalContentAlignment(playback.HorizontalContentAlignment());
    entry.VerticalContentAlignment(playback.VerticalContentAlignment());
    entry.Background(playback.Background());
    entry.BorderBrush(playback.BorderBrush());
    entry.BorderThickness(playback.BorderThickness());
    entry.CornerRadius(playback.CornerRadius());
    entry.Content(content);
    Name(entry, "AMPIFY_SettingsEntry", "Ampify");
    automation::AutomationProperties::SetHelpText(entry, Wide(i18n::Text("settings.entryHelp")));

    UiModel* model = &shared.model;
    Journal* journal = &shared.journal;
    entry.Click([model, journal](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {
        try {
            model->Navigate(kAmpifyPageOwner, kAmpifyPagePath);
            journal->Write("Settings: Ampify page opened from the Ampify row");
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return entry;
}

}  // namespace

// Puts the Ampify row after Apple's last row (Advanced) of the Settings page, once per page.
void WatchSettingsEntry(UiService::Shared& shared, const std::shared_ptr<WindowContext>& context) {
    xaml::FrameworkElement page = context->foundMainSettings.get();
    if (!page || !page.IsLoaded()) return;
    if (context->entryPage.get() == page && context->settingsEntry && context->settingsEntry.Parent()) return;

    std::vector<ProbeNode> nodes;
    std::vector<xaml::DependencyObject> objects;
    CollectPage(page, nodes, objects);
    std::optional<int> playbackTitle = FindNamed(nodes, "PlaybackNavigationViewItem");
    controls::Button playback = RowOf(nodes, objects, playbackTitle);
    if (!playback) return;  // its rows appear a few layout passes after Loaded: the next refresh tries again
    auto panel = media::VisualTreeHelper::GetParent(playback).try_as<controls::Panel>();
    if (!panel) {
        shared.Once("settings-entry-panel", "Settings: Apple's rows are not in a panel, Ampify row not added");
        return;
    }

    controls::TextBlock titleModel = objects[*playbackTitle].try_as<controls::TextBlock>();
    controls::TextBlock textModel{nullptr};
    if (auto texts = media::VisualTreeHelper::GetParent(titleModel).try_as<controls::Panel>(); texts && texts.Children().Size() > 1) {
        textModel = texts.Children().GetAt(1).try_as<controls::TextBlock>();
    }
    RemoveFromParent(context->settingsEntry);
    context->settingsEntry = BuildSettingsEntry(shared, playback, titleModel, textModel);

    auto children = panel.Children();
    std::uint32_t at = children.Size();
    controls::Button last = RowOf(nodes, objects, FindNamed(nodes, "AdvancedNavigationViewItem"));
    std::uint32_t index = 0;
    if (last && children.IndexOf(last, index)) at = index + 1;
    children.InsertAt(at, context->settingsEntry);
    context->entryPage = winrt::make_weak(page);
    shared.journal.Write("Settings: row \"Ampify\" added to the Settings page");
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
