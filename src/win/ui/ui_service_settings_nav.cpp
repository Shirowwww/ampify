// The tabs, the search and the folds of Ampify's settings page (SettingsNav): one tab shows one pane, the search looks
// through all of them, and each element's own settings stay folded under its name until opened.

#if defined(AMPIFY_WITH_XAML)

#include "ui_service_detail.hpp"

#include "ui_motion.hpp"

#include <winrt/Windows.UI.Xaml.Interop.h>

namespace ampify::win::ui_service_detail {

namespace {

constexpr double kPaneSpacing = 24;

xaml::Visibility Show(bool shown) {
    return shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
}

media::SolidColorBrush Clear() {
    return media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0});
}

bool Matches(const settings_panel::SettingText& text, const std::string& query) {
    if (text.label.empty() && text.description.empty()) return false;
    return !settings_panel::MatchingSettings({text}, query).empty();
}

bool AnyMatches(const std::vector<settings_panel::SettingText>& texts, const std::string& query) {
    return !settings_panel::MatchingSettings(texts, query).empty();
}

// WinUI's own inset of an Expander's header. Its template reads it before the fold's resources: the header takes it back.
constexpr double kExpanderHeaderInset = 16;
// The height of WinUI's chevron: enough for a header of one line, where an Expander keeps 48.
constexpr double kBareFoldHeight = 32;

// The Expander is WinUI's own (its slide and chevron come with it, and themes colour it through its Expander*
// brushes); inside a card it drops its own card look and lines up with the rows.
void FlattenFold(const controls::Expander& fold) {
    auto resources = fold.Resources();
    for (const wchar_t* key : {L"ExpanderHeaderBackground", L"ExpanderContentBackground", L"ExpanderHeaderBorderBrush",
                               L"ExpanderContentBorderBrush"}) {
        resources.Insert(winrt::box_value(key), Clear());
    }
    resources.Insert(winrt::box_value(L"ExpanderHeaderBorderThickness"), winrt::box_value(xaml::Thickness{0, 0, 0, 0}));
    resources.Insert(winrt::box_value(L"ExpanderContentDownBorderThickness"), winrt::box_value(xaml::Thickness{0, 0, 0, 0}));
    resources.Insert(winrt::box_value(L"ExpanderHeaderPadding"), winrt::box_value(xaml::Thickness{0, 0, 0, 0}));
    resources.Insert(winrt::box_value(L"ExpanderContentPadding"), winrt::box_value(xaml::Thickness{0, 4, 0, 8}));
}

std::string CountText(std::size_t count) {
    return count == 1 ? i18n::Text("settings.countOne")
                      : i18n::Text("settings.countMany", {{"count", std::to_string(count)}});
}

// The fold's header: the element's name and kind, its number of settings on the right; or only that number when the
// row above already names the element (an extension).
// `title` in the place of the name says what the fold holds, with no kind under it.
xaml::FrameworkElement FoldHeader(UiService::Shared& shared, const uirender::ModEntry& mod, bool named, const std::string& title) {
    controls::Grid header;
    header.ColumnSpacing(16);
    header.Margin(xaml::Thickness{-kExpanderHeaderInset, 0, 0, 0});
    controls::ColumnDefinition text;
    text.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
    controls::ColumnDefinition count;
    count.Width(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
    header.ColumnDefinitions().Append(text);
    header.ColumnDefinitions().Append(count);
    controls::StackPanel titles;
    titles.VerticalAlignment(xaml::VerticalAlignment::Center);
    titles.Padding(xaml::Thickness{0, 8, 0, 8});
    if (named) {
        const std::string shown = title.empty() ? mod.NameIn(i18n::Language()) : title;
        titles.Children().Append(MakeText(Wide(shown).c_str(), "body", false, &shared.probe));
        if (title.empty()) {
            titles.Children().Append(MakeText(
                Wide(i18n::Text(mod.kind == ElementKind::Snippet ? "mods.kindSnippet" : "mods.kindTheme")).c_str(), "caption",
                true, &shared.probe));
        }
        controls::TextBlock number = MakeText(Wide(CountText(mod.settings.size())).c_str(), "caption", true, &shared.probe);
        number.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetColumn(number, 1);
        header.Children().Append(number);
    } else {
        titles.Children().Append(MakeText(Wide(CountText(mod.settings.size())).c_str(), "caption", true, &shared.probe));
    }
    header.Children().InsertAt(0, titles);
    return header;
}

// A tab chosen in the bar. Setting the bar's selection from the code (the page built again) tells it back here: the
// tab already shown changes nothing.
void SelectTab(UiService::Shared& shared, SettingsNav& nav, std::size_t tab) {
    if (tab >= nav.panes.size()) return;
    if (tab == shared.settingsTab && shared.settingsQuery.empty()) return;
    shared.settingsTab = tab;
    shared.settingsQuery.clear();
    if (nav.search) nav.search.Text(L"");  // its TextChanged comes later and finds the query already empty
    ShowSettingsState(shared, nav, true);
}

// WinUI's NavigationView with its items at the top, the control of Apple Music's sidebar: the accent pill slides from
// one tab to the next as it does there, and the arrow keys and tabs for screen readers come with it. Only its row of
// items is used: the panes are below, in their own Frame.
// Inside Apple Music its items draw their text in WebDings (boxes for Korean), as WinUI's accent and dialog buttons do:
// each tab takes WinUI's own text font, as a TextBlock has.
controls::NavigationView TabBar(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav) {
    controls::NavigationView bar;
    Name(bar, "AMPIFY_SettingsTabs");
    bar.PaneDisplayMode(controls::NavigationViewPaneDisplayMode::Top);
    bar.IsSettingsVisible(false);
    bar.IsBackButtonVisible(controls::NavigationViewBackButtonVisible::Collapsed);
    bar.IsPaneToggleButtonVisible(false);
    bar.IsTitleBarAutoPaddingEnabled(false);
    bar.AlwaysShowHeader(false);
    bar.SelectionFollowsFocus(controls::NavigationViewSelectionFollowsFocus::Enabled);
    auto resources = bar.Resources();
    for (const wchar_t* key : {L"NavigationViewTopPaneBackground", L"NavigationViewContentBackground",
                               L"NavigationViewContentGridBorderBrush"}) {
        resources.Insert(winrt::box_value(key), Clear());  // the row lies on the page, and its empty content is no card
    }
    // The first tab starts where the page's content does: an item has a margin of 4 of its own.
    resources.Insert(winrt::box_value(L"TopNavigationViewTopNavGridMargin"),
                     winrt::box_value(xaml::Thickness{-4, 0, 0, 0}));
    for (std::size_t index = 0; index < nav->panes.size(); index++) {
        SettingsNav::Pane& pane = nav->panes[index];
        std::string title = Utf8(pane.heading.as<controls::TextBlock>().Text());
        controls::NavigationViewItem tab;
        tab.FontFamily(media::FontFamily::XamlAutoFontFamily());
        tab.Content(winrt::box_value(Wide(title)));
        Name(tab, "AMPIFY_SettingsTab_" + std::to_string(index), title);
        bar.MenuItems().Append(tab);
        pane.tab = tab;
    }
    if (shared.settingsTab < nav->panes.size()) bar.SelectedItem(nav->panes[shared.settingsTab].tab);
    nav->pill = SelectionPill::Follow(bar);
    UiService::Shared* owner = &shared;
    std::weak_ptr<SettingsNav> weak = nav;
    bar.SelectionChanged([owner, weak](controls::NavigationView const& sender,
                                       controls::NavigationViewSelectionChangedEventArgs const& args) noexcept {
        try {
            auto live = weak.lock();
            std::uint32_t index = 0;
            if (live && sender.MenuItems().IndexOf(args.SelectedItem(), index)) SelectTab(*owner, *live, index);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    return bar;
}

// WinUI's search box, with its magnifier and its clear button. Every change of its text counts, typed or not: the
// clear button, a tab chosen and Escape empty it too.
controls::AutoSuggestBox SearchField(UiService::Shared& shared, const std::weak_ptr<SettingsNav>& weak) {
    controls::AutoSuggestBox search;
    search.QueryIcon(controls::SymbolIcon(controls::Symbol::Find));
    search.PlaceholderText(Wide(i18n::Text("settings.search")));
    search.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    Name(search, "AMPIFY_SettingsSearch", i18n::Text("settings.search"));
    search.Text(Wide(shared.settingsQuery));
    UiService::Shared* owner = &shared;
    search.TextChanged([owner, weak](controls::AutoSuggestBox const& sender,
                                     controls::AutoSuggestBoxTextChangedEventArgs const&) noexcept {
        try {
            std::string query = Utf8(sender.Text());
            if (query == owner->settingsQuery) return;
            owner->settingsQuery = query;
            if (auto nav = weak.lock()) ShowSettingsState(*owner, *nav, true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    // Escape empties the search. The box's own Escape only puts back what was typed and marks the key handled, so this
    // listens to handled keys too.
    xaml::Input::KeyEventHandler escape([owner, weak](IInspectable const& sender,
                                                      xaml::Input::KeyRoutedEventArgs const& args) noexcept {
        try {
            if (args.Key() != winrt::Windows::System::VirtualKey::Escape || owner->settingsQuery.empty()) return;
            owner->settingsQuery.clear();
            sender.as<controls::AutoSuggestBox>().Text(L"");
            if (auto nav = weak.lock()) ShowSettingsState(*owner, *nav, true);
            args.Handled(true);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    search.AddHandler(xaml::UIElement::KeyDownEvent(), winrt::box_value(escape), true);
    return search;
}

// What one row shows: everything while browsing (a row of folds only when it has some); while searching, the row when
// its own text matches, else only its folds that match, opened.
bool ShowRow(UiService::Shared& shared, SettingsNav::Row& row, const std::string& query) {
    bool searching = !query.empty();
    bool own = searching ? Matches(row.text, query) : !row.text.label.empty();
    bool any = own;
    bool firstFold = true;
    for (SettingsFold& fold : row.folds) {
        bool open = shared.openFolds.contains(fold.key);
        bool shown = !searching || own || AnyMatches(fold.texts, query);
        if (searching && !own && shown) open = true;
        fold.expander.Visibility(Show(shown));
        if (fold.divider) fold.divider.Visibility(Show(shown && !firstFold));
        if (shown) firstFold = false;
        if (fold.expander.IsExpanded() != open) fold.expander.IsExpanded(open);
        any = any || shown;
    }
    row.unit.Visibility(Show(any));
    return any;
}

}  // namespace

controls::StackPanel AddSettingsPane(UiService::Shared&, SettingsNav& nav, const std::string& tabKey) {
    SettingsNav::Pane pane;
    pane.panel = controls::StackPanel();
    pane.panel.Spacing(kPaneSpacing);
    const std::string title = i18n::Text(tabKey);
    controls::TextBlock heading = MakeText(Wide(title).c_str(), "subtitle", false, nullptr);
    automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level2);
    pane.heading = heading;
    pane.panel.Children().Append(heading);
    nav.panes.push_back(pane);
    return pane.panel;
}

// A heading (none for a pane's first, unnamed group), a line on what it holds, then one card whose rows are split by
// lines, as Apple groups its own settings.
controls::StackPanel AddSettingsGroup(UiService::Shared& shared, SettingsNav& nav, const std::string& name,
                                      const std::string& titleKey, const std::string& subtitleKey) {
    controls::StackPanel whole;
    whole.Spacing(4);
    Name(whole, "AMPIFY_Settings_" + name, titleKey.empty() ? name : i18n::Text(titleKey));
    if (!titleKey.empty()) {
        controls::TextBlock heading = MakeText(Wide(i18n::Text(titleKey)).c_str(), "bodyStrong", false, &shared.probe);
        automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level3);
        whole.Children().Append(heading);
    }
    if (!subtitleKey.empty()) {
        whole.Children().Append(MakeText(Wide(i18n::Text(subtitleKey)).c_str(), "caption", true, &shared.probe));
    }
    controls::Border card = MakeCardBorder(shared.probe);
    card.Margin(xaml::Thickness{0, titleKey.empty() && subtitleKey.empty() ? 0.0 : 6.0, 0, 0});
    controls::StackPanel rows;
    rows.Spacing(12);
    card.Child(rows);
    whole.Children().Append(card);
    const SettingsNav::Pane& pane = nav.panes.back();
    (pane.groups ? pane.groups : pane.panel).Children().Append(whole);
    nav.groups.push_back({whole, nav.panes.size() - 1, {}});
    return rows;
}

std::size_t AddSettingsRow(SettingsNav& nav, const controls::StackPanel& rows, const xaml::FrameworkElement& row,
                           settings_panel::SettingText text) {
    controls::StackPanel unit;
    unit.Spacing(12);
    xaml::FrameworkElement divider{nullptr};
    if (rows.Children().Size() > 0) {
        divider = MakeDivider();
        unit.Children().Append(divider);
    }
    unit.Children().Append(row);
    rows.Children().Append(unit);
    nav.rows.push_back({unit, divider, std::move(text), {}});
    nav.groups.back().rows.push_back(nav.rows.size() - 1);
    return nav.rows.size() - 1;
}

controls::Expander AddSettingsFold(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav, std::size_t row,
                                   const uirender::ModEntry& mod, bool named, const std::string& title) {
    controls::Expander fold;
    FlattenFold(fold);
    if (!named) fold.MinHeight(kBareFoldHeight);
    fold.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    fold.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    std::string key = std::string(ToString(mod.kind)) + ":" + mod.id;
    Name(fold, "AMPIFY_SettingsFold_" + mod.id, mod.NameIn(i18n::Language()));
    fold.Header(FoldHeader(shared, mod, named, title));
    fold.Content(ModSettings(shared, mod));
    fold.IsExpanded(shared.openFolds.contains(key));
    UiService::Shared* owner = &shared;
    std::weak_ptr<SettingsNav> weak = nav;
    fold.Expanding([owner, weak, key](controls::Expander const&, controls::ExpanderExpandingEventArgs const&) noexcept {
        try {
            if (auto live = weak.lock(); live && !live->searching) owner->openFolds.insert(key);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    fold.Collapsed([owner, weak, key](controls::Expander const&, controls::ExpanderCollapsedEventArgs const&) noexcept {
        try {
            if (auto live = weak.lock(); live && !live->searching) owner->openFolds.erase(key);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    std::vector<settings_panel::SettingText> texts{{mod.NameIn(i18n::Language()), mod.DescriptionIn(i18n::Language())}};
    for (settings_panel::SettingText& text : ElementSettingTexts(mod)) texts.push_back(std::move(text));
    if (row < nav->rows.size()) nav->rows[row].folds.push_back({fold, std::move(key), std::move(texts)});
    return fold;
}

// The search over the whole page, then one tab per pane.
xaml::FrameworkElement SettingsNavBar(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav) {
    controls::StackPanel bar;
    bar.Spacing(12);
    nav->search = SearchField(shared, nav);
    bar.Children().Append(nav->search);
    nav->tabs = TabBar(shared, nav);
    bar.Children().Append(nav->tabs);
    return bar;
}

xaml::FrameworkElement SettingsPanes(UiService::Shared& shared, const std::shared_ptr<SettingsNav>& nav) {
    nav->host = controls::StackPanel();
    nav->frame = controls::Frame();
    nav->frame.IsNavigationStackEnabled(false);
    nav->host.Children().Append(nav->frame);
    nav->found = controls::StackPanel();
    nav->found.Spacing(kPaneSpacing);
    nav->host.Children().Append(nav->found);
    nav->none = MakeText(Wide(i18n::Text("settings.noMatch")).c_str(), "body", true, &shared.probe);
    nav->host.Children().Append(nav->none);
    if (shared.settingsTab >= nav->panes.size()) shared.settingsTab = 0;
    ShowSettingsState(shared, *nav, false);
    return nav->host;
}

namespace {

enum class PaneMove { None, FromLeft, FromRight };

// The Frame goes to a new Page that holds the pane. From another tab, with the transition of Apple's Settings subpages,
// from the side the new tab is on, as WinUI's own samples change the page under their tabs.
void ShowPane(SettingsNav& nav, const controls::StackPanel& pane, PaneMove move) {
    namespace animation = media::Animation;
    animation::NavigationTransitionInfo info = animation::SuppressNavigationTransitionInfo();
    if (move != PaneMove::None) {
        animation::SlideNavigationTransitionInfo slide;
        slide.Effect(move == PaneMove::FromRight ? animation::SlideNavigationTransitionEffect::FromRight
                                                 : animation::SlideNavigationTransitionEffect::FromLeft);
        info = slide;
    }
    RemoveFromParent(pane);  // the search's list, or an earlier Page of this pane
    nav.frame.Navigate(winrt::xaml_typename<controls::Page>(), nullptr, info);
    auto page = nav.frame.Content().try_as<controls::Page>();
    if (!page) return;
    page.Background(nullptr);  // see-through, whatever an app-wide style gives it
    page.Content(pane);
}

}  // namespace

// Browsing: the chosen tab's pane, its rows and folds as left. Searching: every pane with a match, under its name, and
// in it the groups and rows that match, the first line of each card hidden so no card starts with a line.
void ShowSettingsState(UiService::Shared& shared, SettingsNav& nav, bool animate) {
    const std::string& query = shared.settingsQuery;
    bool searching = !query.empty();
    nav.searching = true;
    std::vector<bool> paneShown(nav.panes.size(), false);
    bool anything = false;
    for (const SettingsNav::Group& group : nav.groups) {
        bool groupShown = false;
        bool first = true;
        for (std::size_t index : group.rows) {
            SettingsNav::Row& row = nav.rows[index];
            bool shown = ShowRow(shared, row, query);
            if (row.divider) row.divider.Visibility(Show(shown && !first));
            if (shown) first = false;
            groupShown = groupShown || shown;
        }
        group.whole.Visibility(Show(groupShown));
        if (groupShown) paneShown[group.pane] = true;
    }
    nav.searching = false;

    const bool listed = nav.found && nav.found.Children().Size() > 0;
    if (searching && nav.found && !listed) {
        for (const SettingsNav::Pane& pane : nav.panes) {
            RemoveFromParent(pane.panel);
            nav.found.Children().Append(pane.panel);
        }
    } else if (!searching && listed) {
        nav.found.Children().Clear();
    }
    for (std::size_t index = 0; index < nav.panes.size(); index++) {
        SettingsNav::Pane& pane = nav.panes[index];
        bool shown = searching ? paneShown[index] : index == shared.settingsTab;
        pane.panel.Visibility(Show(shown));
        pane.heading.Visibility(Show(searching));
        if (pane.aside) pane.aside.Visibility(Show(!searching));
        anything = anything || shown;
    }
    if (nav.none) nav.none.Visibility(Show(searching && !anything));
    // A search shows every tab's matches, each under its pane's name: the bar steps aside until it is emptied.
    if (nav.tabs) {
        nav.tabs.Visibility(Show(!searching));
        if (!searching && shared.settingsTab < nav.panes.size() && nav.tabs.SelectedItem() != nav.panes[shared.settingsTab].tab) {
            nav.tabs.SelectedItem(nav.panes[shared.settingsTab].tab);
        }
    }

    // Only a change of what is shown moves in: a new tab, the search starting or ending. Typing on does not.
    std::size_t shownPane = searching ? nav.panes.size() : shared.settingsTab;
    if (!nav.host) return;  // the page is still being built: nothing is shown yet
    const std::size_t before = nav.shownPane;
    const bool changed = shownPane != before || searching != nav.wasSearching;
    nav.shownPane = shownPane;
    nav.wasSearching = searching;
    if (!changed) return;
    const bool fromTab = animate && !searching && before < nav.panes.size();
    if (!searching) {
        ShowPane(nav, nav.panes[shownPane].panel,
                 !fromTab ? PaneMove::None : shownPane > before ? PaneMove::FromRight : PaneMove::FromLeft);
    }
    if (animate && !fromTab) motion::Enter(nav.host);
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
