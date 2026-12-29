// The stable class names (src/core/theme/builtins.cpp) against paths read from saved trees of Apple Music 1.1792: the
// home page and the welcome dialog of the CI bench. A path is written root first, one element per word
// (Type#Name, or Type when it has no name); the last element is the one a class must find or leave alone.

#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/core/theme/builtins.hpp"
#include "../../src/core/theme/selector.hpp"
#include "../test.hpp"

namespace th = ampify::theme;

namespace {

std::vector<th::NodeInfo> PathNodes(const std::string& path) {
    std::vector<th::NodeInfo> nodes;
    std::istringstream words(path);
    std::string word;
    while (words >> word) {
        th::NodeInfo node;
        size_t hash = word.find('#');
        node.type = word.substr(0, hash);
        if (hash != std::string::npos) node.name = word.substr(hash + 1);
        node.id = nodes.size() + 1;
        node.parent = static_cast<int>(nodes.size()) - 1;
        node.depth = static_cast<int>(nodes.size());
        node.position = 0;
        node.siblings = 1;
        nodes.push_back(std::move(node));
    }
    return nodes;
}

// A tree from its elements, each with its depth, listed as the snapshot lists them: every subtree right after its
// element.
std::vector<th::NodeInfo> TreeNodes(const std::vector<std::pair<int, std::string>>& elements) {
    std::vector<th::NodeInfo> nodes;
    for (const auto& [depth, word] : elements) {
        th::NodeInfo node;
        size_t hash = word.find('#');
        node.type = word.substr(0, hash);
        if (hash != std::string::npos) node.name = word.substr(hash + 1);
        node.id = nodes.size() + 1;
        node.depth = depth;
        node.parent = -1;
        for (int k = static_cast<int>(nodes.size()) - 1; k >= 0 && depth > 0; k--) {
            if (nodes[k].depth == depth - 1) {
                node.parent = k;
                break;
            }
        }
        node.position = 0;
        node.siblings = 1;
        nodes.push_back(std::move(node));
    }
    return nodes;
}

// Whether a selector, its classes written out, finds nodes[index].
bool SelectorFinds(const std::string& text, const std::vector<th::NodeInfo>& nodes, int index) {
    std::optional<std::vector<std::string>> forms = th::ExpandClasses(text);
    CHECK(forms.has_value());
    if (!forms) return false;
    for (const std::string& form : *forms) {
        std::optional<th::Selector> selector = th::ParseSelector(form);
        if (selector && th::Matches(*selector, nodes, index)) return true;
    }
    return false;
}

bool ClassFindsLast(const std::string& name, const std::string& path) {
    std::optional<std::vector<std::string>> forms = th::ClassSelectors(name);
    CHECK(forms.has_value());
    if (!forms) return false;
    std::vector<th::NodeInfo> nodes = PathNodes(path);
    for (const std::string& form : *forms) {
        std::optional<th::Selector> selector = th::ParseSelector(form);
        if (selector && th::Matches(*selector, nodes, static_cast<int>(nodes.size()) - 1)) return true;
    }
    return false;
}

const std::string kDialog = "Popup GDPRWelcomeDialog Border#Container Grid#LayoutRoot Border#BackgroundElement";
const std::string kDialogSpace = kDialog + " Grid#DialogSpace";
const std::string kMainWindow = "MainPage Grid#PageRoot Sidebar#MainSidebar Grid NavigationView#NavView Grid#RootGrid";
const std::string kSidebar = kMainWindow + " Grid SplitView#RootSplitView Grid Grid#PaneRoot";
const std::string kContent =
    kMainWindow + " Grid SplitView#RootSplitView Grid Grid#ContentRoot Border Grid#ContentGrid";
const std::string kPlaybar = kContent + " Grid#TransportBar";
const std::string kInfoBar = kContent + " InfoBar#topInfoBar Border#ContentRoot Grid";
const std::string kStackedPage = kContent + " Frame#ContentFrame ContentPage Grid#MainContent Grid#StackedPageContent";
const std::string kPageList = kStackedPage + " ListView Border ScrollViewer#ScrollViewer";
const std::string kShelfTitle = kPageList + " ScrollContentPresenter ItemsStackPanel ListViewItemPresenter#Root " +
                                "StackPanel#StackedGridSectionContent Grid#DefaultSectionHeaderContent";

struct Found {
    const char* name;
    std::string path;
};

}  // namespace

TEST_CASE(Names_EveryClassIsLowercaseKebabAndOnlyOnce) {
    std::set<std::string> seen;
    for (const std::string& name : th::ClassNames()) {
        CHECK(seen.insert(name).second);
        CHECK(!name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == std::string::npos);
    }
}

TEST_CASE(Names_DialogPartsAreFoundWhateverTheDialogsType) {
    const std::vector<Found> found{
        {"dialog", kDialog},
        {"dialog-scrim", "Popup Rectangle#SmokeLayerBackground"},
        {"dialog-title", kDialogSpace + " ScrollViewer#ContentScrollViewer Border#Root Grid ContentControl#Title"},
        {"dialog-content", kDialogSpace + " ScrollViewer#ContentScrollViewer Border#Root Grid ContentPresenter#Content"},
        {"dialog-body", kDialogSpace + " ScrollViewer#ContentScrollViewer Border#Root Grid "
                                       "ScrollContentPresenter#ScrollContentPresenter Grid"},
        {"dialog-buttons", kDialogSpace + " Grid#CommandSpace"},
        {"dialog-primary", kDialogSpace + " Grid#CommandSpace Button#PrimaryButton"},
        {"dialog-secondary", kDialogSpace + " Grid#CommandSpace Button#SecondaryButton"},
        {"dialog-close", kDialogSpace + " Grid#CommandSpace Button#CloseButton"},
        {"dialog-checkbox", kDialogSpace + " ScrollViewer#ContentScrollViewer CheckBox#AskUserCheckbox"},
    };
    for (const Found& item : found) CHECK(ClassFindsLast(item.name, item.path));
    CHECK(ClassFindsLast("dialog", "Popup AMP.UI.Views.EditPlaylistDialog Border#Container Grid#LayoutRoot "
                                   "Border#BackgroundElement"));
}

TEST_CASE(Names_DialogNamesLeaveTheWindowAlone) {
    // A banner has a close button of its own name, and other templates have a Grid#LayoutRoot and a ContentPresenter.
    CHECK(!ClassFindsLast("dialog-close", kInfoBar + " Button#CloseButton"));
    CHECK(ClassFindsLast("info-bar-close", kInfoBar + " Button#CloseButton"));
    CHECK(!ClassFindsLast("dialog", kSidebar + " Border Grid#PaneContentGrid Grid#LayoutRoot Border#BackgroundElement"));
    CHECK(!ClassFindsLast("dialog-content", kPlaybar + " ContentPresenter#Content"));
    CHECK(!ClassFindsLast("dialog-checkbox", kSidebar + " CheckBox"));
}

TEST_CASE(Names_BannerSidebarAndSearchPartsAreFound) {
    const std::vector<Found> found{
        {"info-bar-icon", kInfoBar + " Grid#StandardIconArea"},
        {"info-bar-icon", kInfoBar + " Viewbox#UserIconBox"},
        {"info-bar-title", kInfoBar + " InfoBarPanel TextBlock#Title"},
        {"info-bar-message", kInfoBar + " InfoBarPanel TextBlock#Message"},
        {"info-bar-content", kInfoBar + " ContentPresenter#ContentArea"},
        {"more-button", kSidebar + " Border Grid#PaneContentGrid Grid#PaneHeaderGrid ContentControl#PaneHeaderContentBorder "
                                   "ContentPresenter Grid MenuButton#MoreButton"},
        {"more-icon", kSidebar + " Border Grid#PaneContentGrid Grid#PaneHeaderGrid ContentControl#PaneHeaderContentBorder "
                                 "ContentPresenter Grid MenuButton#MoreButton Grid#LayoutRoot Border#IconColumn "
                                 "Viewbox#IconBox Border ContentPresenter#Icon"},
        {"topnav", kMainWindow + " Grid StackPanel#TopNavArea"},
        {"search-input", kSidebar + " Border Grid#PaneContentGrid Grid#AutoSuggestArea ContentControl#PaneAutoSuggestBoxPresenter "
                                    "ContentPresenter AutoSuggestBox Grid#LayoutRoot TextBox#TextBox"},
        {"search-button", kSidebar + " Border Grid#PaneContentGrid Grid#AutoSuggestArea AutoSuggestBox Grid#LayoutRoot "
                                     "TextBox#TextBox Grid Button#QueryButton"},
        {"sidebar-border", kSidebar + " Rectangle#HCPaneBorder"},
        {"sidebar-chevron", kSidebar + " Border Grid#PaneContentGrid ScrollViewer#MenuItemsScrollViewer "
                                       "ItemsRepeater#MenuItemsHost NavigationViewItem Grid#NVIRootGrid "
                                       "NavigationViewItemPresenter#NavigationViewItemPresenter Grid#LayoutRoot "
                                       "Grid#ExpandCollapseChevron AnimatedIcon#ExpandCollapseChevronIcon"},
        {"sidebar-footer-scroll", kSidebar + " Border Grid#PaneContentGrid Grid#ItemsContainerGrid "
                                             "ItemsRepeaterScrollHost ScrollViewer#FooterItemsScrollViewer"},
        {"account-badge", kSidebar + " PersonPicture#smallPersonPicture Grid#RootGrid Grid#BadgeGrid"},
    };
    for (const Found& item : found) CHECK(ClassFindsLast(item.name, item.path));
}

TEST_CASE(Names_TheSidebarEdgeAndThePanelEdgeAreTold) {
    const std::string lyricsPane = kContent + " SplitView#ContentSplitView Grid Grid#PaneRoot Rectangle#HCPaneBorder";
    CHECK(ClassFindsLast("lyrics-panel-border", lyricsPane));
    CHECK(!ClassFindsLast("sidebar-border", lyricsPane));
    CHECK(!ClassFindsLast("lyrics-panel-border", kSidebar + " Rectangle#HCPaneBorder"));
}

// Apple's settings page holds a NavigationView of its own, its pane empty: the window's sidebar and page column took it
// for theirs, and every theme drew its sidebar panel over the settings.
TEST_CASE(Names_TheSettingsPagesNavigationViewIsNotTheWindowsSidebar) {
    const std::string settings = kContent + " Frame#ContentFrame ContentPresenter SettingsPage Grid " +
                                 "NavigationView#SettingsNavView Grid#RootGrid Grid SplitView#RootSplitView Grid";
    CHECK(!ClassFindsLast("sidebar", settings + " Grid#PaneRoot"));
    CHECK(!ClassFindsLast("sidebar-column", settings + " Grid#PaneRoot Border Grid#PaneContentGrid"));
    CHECK(!ClassFindsLast("sidebar-border", settings + " Grid#PaneRoot Rectangle#HCPaneBorder"));
    CHECK(!ClassFindsLast("main-column", settings + " Grid#ContentRoot Border"));
    CHECK(!ClassFindsLast("main-column", settings + " Grid#ContentRoot Border Grid#ContentGrid"));

    CHECK(ClassFindsLast("sidebar", kSidebar));
    CHECK(ClassFindsLast("sidebar-column", kSidebar + " Border Grid#PaneContentGrid"));
    CHECK(ClassFindsLast("main-column", kContent));
}

// An album of several discs is a stacked page, as Home is: the cover's tint behind it tells it apart, as an artist's
// picture does an artist's page. Themes hide that tint on `.list-page > .page-background`.
TEST_CASE(Names_AnAlbumOfSeveralDiscsIsAListPage) {
    auto page = [](const std::string& layout, const std::string& background) {
        std::vector<std::pair<int, std::string>> elements{{0, "ContentPage"}, {1, "Grid#MainContent"}, {2, layout}};
        if (!background.empty()) {
            elements.push_back({3, "ContentPresenter#PageBackground"});
            elements.push_back({4, background});
        }
        elements.push_back({3, "ListView"});
        elements.push_back({3, "Border"});
        return TreeNodes(elements);
    };
    const std::vector<th::NodeInfo> album = page("Grid#StackedPageContent", "Grid");
    CHECK(SelectorFinds(".list-page", album, 2));
    CHECK(SelectorFinds(".stacked-page", album, 2));
    CHECK(SelectorFinds(".list-page > .page-background", album, 3));

    const std::vector<th::NodeInfo> artist = page("Grid#StackedPageContent", "ArtistPageBackgroundView");
    CHECK(!SelectorFinds(".list-page", artist, 2));
    CHECK(!SelectorFinds(".list-page > .page-background", artist, 3));

    const std::vector<th::NodeInfo> home = page("Grid#StackedPageContent", "");
    CHECK(!SelectorFinds(".list-page", home, 2));
    CHECK(SelectorFinds(".stacked-page", home, 2));

    const std::vector<th::NodeInfo> playlist = page("Grid#FixedListPageContent", "Grid");
    CHECK(SelectorFinds(".list-page", playlist, 2));
    CHECK(SelectorFinds(".list-page > .page-background", playlist, 3));
}

// Apple's Settings keep 64 empty pixels over their pages for a bar at the top, as the other pages do: the bottom bar
// takes that space back through .page-top-spacer there too.
TEST_CASE(Names_TheSettingsTopSpaceIsAPageTopSpacer) {
    const std::vector<th::NodeInfo> settings = TreeNodes({{0, "SettingsPage"}, {1, "Grid"}, {2, "Grid"},
                                                          {2, "NavigationView#SettingsNavView"}, {3, "Grid#RootGrid"},
                                                          {4, "Grid"}});
    CHECK(SelectorFinds(".page-top-spacer", settings, 2));
    CHECK(!SelectorFinds(".page-top-spacer", settings, 1));
    CHECK(!SelectorFinds(".page-top-spacer", settings, 5));  // a grid of its navigation
}

// An album's or a playlist's page has its coloured backdrop before that space since Apple Music 1.1795.
TEST_CASE(Names_TheListPagesTopSpaceIsAPageTopSpacer) {
    const std::vector<th::NodeInfo> now = TreeNodes({{0, "Grid#FixedListPageContent"}, {1, "ContentPresenter#PageBackground"},
                                                     {2, "Grid"}, {1, "Grid"}, {1, "ContentControl#PageHeaderBar"},
                                                     {2, "Grid"}, {1, "ListView"}});
    CHECK(SelectorFinds(".page-top-spacer", now, 3));
    CHECK(!SelectorFinds(".page-top-spacer", now, 2));  // the backdrop's own grid
    CHECK(!SelectorFinds(".page-top-spacer", now, 5));  // the header's

    const std::vector<th::NodeInfo> before = TreeNodes({{0, "Grid#FixedListPageContent"}, {1, "Grid"}, {1, "ListView"}});
    CHECK(SelectorFinds(".page-top-spacer", before, 1));
}

TEST_CASE(Names_MoreButtonIsTheSidebarsAndKeepsItsOldName) {
    const std::string more = kSidebar + " Border Grid#PaneContentGrid Grid#PaneHeaderGrid " +
                             "ContentControl#PaneHeaderContentBorder ContentPresenter Grid MenuButton#MoreButton";
    CHECK(ClassFindsLast("more-button", more));
    CHECK(ClassFindsLast("lcd-more-button", more));  // the name written before it, for the themes that use it
}

TEST_CASE(Names_PlaybarGlyphsAndDisplayPartsAreFound) {
    const std::string transport = kPlaybar + " Grid TransportControl#TransportControl";
    const std::string lcd = kPlaybar + " Grid NowPlayingControl#LCD";
    const std::vector<Found> found{
        {"shuffle-icon", transport + " StackPanel ToggleButton#ShuffleButton ContentPresenter#ContentPresenter Grid "
                                     "FontIcon#ShuffleButtonIcon"},
        {"repeat-icon", transport + " StackPanel Button#RepeatButton ContentPresenter#ContentPresenter Grid "
                                    "FontIcon#RepeatButtonIcon"},
        {"transport-icon", transport + " StackPanel AppBarButton Grid#Root Grid#ContentRoot Viewbox#ContentViewbox"},
        {"airplay-icon", kPlaybar + " Grid StackPanel#NowPlayingToggleButtons AirPlayButton Grid Button#AirPlayButton "
                                    "ContentPresenter#ContentPresenter Border FontIcon#AirPlayIcon"},
        {"lcd-loading", lcd + " Grid#LCD Rectangle#Indeterminate"},
        {"lcd-artwork-hover", lcd + " Grid#LCD HoverGrid#ThumbnailHoverGrid Grid#ArtworkHoverContent"},
    };
    for (const Found& item : found) CHECK(ClassFindsLast(item.name, item.path));
    // The shuffle button is a toggle, not one of the three round transport buttons.
    CHECK(!ClassFindsLast("transport-icon", transport + " StackPanel ToggleButton#ShuffleButton Viewbox#ContentViewbox"));
}

TEST_CASE(Names_HomeShelvesCardsAndPagesAreFound) {
    const std::vector<Found> found{
        {"shelf-title-link", kShelfTitle + " StackPanel Hyperlink#Title"},
        {"shelf-title-text", kShelfTitle + " StackPanel Hyperlink#Title Grid TextBlock#JustTextBlock"},
        {"shelf-title-text", kShelfTitle + " StackPanel Hyperlink#Title Grid TextBlock#HyperlinkTextBlock"},
        {"shelf-subtitles", kShelfTitle + " StackPanel ItemsRepeater#SubtitlesRepeater"},
        {"stacked-page-header", kPageList + " ScrollContentPresenter Grid ContentControl#StackedPageHeader"},
        {"page-scroll", kPageList},
        {"card-text-grid", "HoverGrid#BrickLockupSmallContent TitleSubtitleControl Grid "
                           "FirstColumnAdjustableGrid#FirstColumnAdjustableGrid"},
    };
    for (const Found& item : found) CHECK(ClassFindsLast(item.name, item.path));
}

TEST_CASE(Names_PageScrollIsThePagesNotAShelfs) {
    const std::string shelf = kPageList + " ScrollContentPresenter ItemsStackPanel ListViewItemPresenter#Root " +
                              "StackPanel#StackedGridSectionContent GridView#ContentGridView Border ScrollViewer#ScrollViewer";
    CHECK(!ClassFindsLast("page-scroll", shelf));
    CHECK(!ClassFindsLast("shelf-title-text", kPageList + " Hyperlink Grid TextBlock#JustTextBlock"));  // in a dialog
}

TEST_CASE(Names_ScrollBarPartsAreFoundInBothDirections) {
    const std::string vertical = kContent + " ScrollBar#VerticalScrollBar Grid#VerticalRoot";
    const std::string horizontal = kContent + " ScrollBar#HorizontalScrollBar Grid#HorizontalRoot";
    CHECK(ClassFindsLast("scrollbar-thumb", vertical + " Thumb#VerticalThumb"));
    CHECK(ClassFindsLast("scrollbar-thumb", horizontal + " Thumb#HorizontalThumb"));
    CHECK(ClassFindsLast("scrollbar-track", vertical + " Rectangle#VerticalTrackRect"));
    CHECK(ClassFindsLast("scrollbar-track", horizontal + " Rectangle#HorizontalTrackRect"));
    CHECK(ClassFindsLast("scrollbar-arrow", vertical + " RepeatButton#VerticalSmallDecrease"));
    CHECK(ClassFindsLast("scrollbar-arrow", horizontal + " RepeatButton#HorizontalSmallIncrease"));
    // The large steps (the track either side of the thumb) are not arrows.
    CHECK(!ClassFindsLast("scrollbar-arrow", vertical + " RepeatButton#VerticalLargeIncrease"));
}

TEST_CASE(Names_PlayerWindowsAndViewsAreNamedByTheirTypes) {
    CHECK(ClassFindsLast("fullscreen-volume", "FullScreenPlayerPage FullScreenPlayerView Grid VolumeControl#VolumeControl"));
    CHECK(ClassFindsLast("fullscreen-airplay", "FullScreenPlayerPage FullScreenPlayerView Grid AirPlayButton"));
    CHECK(ClassFindsLast("mini-player", "MiniPlayerPage"));
    CHECK(ClassFindsLast("mini-lcd", "MiniPlayerPage MiniPlayerView Grid MiniNowPlayingControl#LCD"));
    CHECK(ClassFindsLast("mini-player-background", "MiniPlayerPage Grid ImmersionLockup#immersionLockup"));
    const std::string lcd = "MiniPlayerPage Grid MiniPlayerView Grid Grid Grid MiniNowPlayingControl#LCD Grid#LCD";
    CHECK(ClassFindsLast("mini-artwork", lcd + " ArtworkImage#ActualArtwork"));
    CHECK(ClassFindsLast("mini-title", lcd + " StackPanel TickerTapeControl#TrackTitleTickerTape ScrollViewer "
                                             "TextBlock#ScrollingText"));
    CHECK(!ClassFindsLast("mini-title", lcd + " StackPanel TickerTapeControl#ArtistTitleTickerTape TextBlock#ScrollingText"));
    const std::string bottom = "MiniPlayerPage Grid MiniPlayerView Grid Grid#BottomContent Grid";
    CHECK(ClassFindsLast("mini-time", bottom + " Grid Grid TextBlock#Duration"));
    CHECK(ClassFindsLast("mini-transport", bottom + " Grid#TransportGrid TransportControl#TransportControl"));
    CHECK(!ClassFindsLast("mini-transport", kPlaybar + " Grid TransportControl#TransportControl"));  // the play bar's
    CHECK(!ClassFindsLast("mini-artwork", kPlaybar + " Grid ArtworkImage#ActualArtwork"));
    CHECK(ClassFindsLast("airplay-panel", "Popup FlyoutPresenter AirPlayView"));
    CHECK(ClassFindsLast("equalizer", "Grid EqualizerView"));
    CHECK(ClassFindsLast("info-panel", "Grid InfoPanelControl"));
    CHECK(!ClassFindsLast("fullscreen-volume", kPlaybar + " Grid VolumeControl#VolumeControl"));
}
