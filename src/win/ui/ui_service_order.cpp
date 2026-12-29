#if defined(AMPIFY_WITH_XAML)

// The Order group of the Look tab: a small Apple Music (order_board.cpp) with the sidebar's entries, the ones Ampify
// adds under them, the playlists and the buttons at the right of the playback bar, each dragged to its place. The
// sidebar's order goes to sidebar.json, which the theme engine applies with `order`; the others to apple.order.*
// (win/sidebar/user_order.cpp, playlist_order.cpp).

#include "ui_service_detail.hpp"

#include <winrt/Windows.UI.Text.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>

#include "../../core/base/i18n.hpp"
#include "../../core/base/settings.hpp"
#include "../../core/base/settings_catalog.hpp"
#include "../../core/theme/layout.hpp"
#include "../../core/base/shared_file.hpp"
#include "../../core/base/text_util.hpp"
#include "../../core/kit/kit_layout.hpp"
#include "../../core/ui_render/mods.hpp"
#include "../../core/ui/user_order.hpp"
#include "../player/player_controls.hpp"
#include "../sidebar/playlist_order.hpp"
#include "../sidebar/user_order.hpp"
#include "../xaml/tree_search.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "order_board.hpp"
#include "ui_motion.hpp"

namespace ampify::win::ui_service_detail {

namespace {

using Keys = OrderBoard::Keys;
using Part = OrderBoard::Part;

constexpr double kEntryIcon = 16;
constexpr std::uint16_t kEntryWeight = 400;
constexpr double kArtwork = 26;
constexpr double kArtworkScale = 2;          // sharp up to a display at 200 %
constexpr std::size_t kPartsSearched = 120;  // under an entry or a button
constexpr const wchar_t* kInk = L"TextFillColorPrimaryBrush";

// What a part of the board orders: its entries, the order they had first and where the order is kept.
struct OrderKind {
    std::vector<OrderEntry> (*entries)() noexcept;
    Keys (*first)() noexcept;
    const char* setting;  // nullptr: sidebar.json
    void (*set)(Keys) noexcept;  // with `keep`, moves the buttons at once: the setting is read again a second or two later
    void (*keep)() noexcept;
    const char* journal;
};

// In the order of OrderBoard::Part.
constexpr std::array<OrderKind, OrderBoard::kParts> kKinds{{
    {SidebarEntries, AppleSidebarOrder, nullptr, nullptr, nullptr, "sidebar"},
    {SidebarAddedEntries, FirstSidebarAddedOrder, kSidebarEntriesOrderKey, SetSidebarAddedOrder, KeepSidebarAddedOrder, "entries added to the sidebar"},
    {PlaylistEntries, ApplePlaylistOrder, kPlaylistOrderKey, SetPlaylistOrder, KeepPlaylistOrder, "playlists"},
    {PlaybarEntries, ApplePlaybarOrder, kPlaybarOrderKey, SetPlaybarOrder, KeepPlaybarOrder, "playback bar's buttons"},
}};

// `keys` in the order of `wanted`; the ones it does not name keep their place.
Keys Ordered(const Keys& keys, const Keys& wanted) {
    Keys ordered;
    for (std::size_t index : UserOrder(keys, wanted)) ordered.push_back(keys[index]);
    return ordered;
}

// sidebar.json keeps the entries it hides; the order follows the board, the entries it holds besides come after. One
// that cannot be parsed is copied beside before it is replaced: the entries it hides are only there.
bool WriteSidebar(UiService::Shared& shared, const std::vector<std::string>& keys, bool reorder, std::string& error) {
    namespace th = theme;
    const std::filesystem::path file = shared.kit / std::string(th::LayoutFileName(th::LayoutKind::Sidebar));
    std::optional<th::LayoutConfig> existing;
    std::error_code failed;
    if (std::optional<std::string> text = ReadWholeFile(file)) {
        std::vector<std::string> problems;
        existing = th::ParseLayout(*text, problems);
        if (!existing) {
            std::filesystem::path aside = file;
            aside += ".invalid";
            std::filesystem::copy_file(file, aside, std::filesystem::copy_options::overwrite_existing, failed);
            if (failed) {
                error = "(sidebar.json is not valid and could not be copied)";
                return false;
            }
            shared.journal.Write("Settings: sidebar.json was not valid, copied to sidebar.json.invalid");
        }
    } else if (!IsMissing(file)) {
        error = "(sidebar.json could not be read)";
        return false;
    }
    th::LayoutConfig config;
    config.reorder = reorder;
    for (const std::string& key : keys) {
        th::LayoutItem item{key, false};
        if (existing) {
            for (const th::LayoutItem& old : existing->items) {
                if (old.name == key) item.hidden = old.hidden;
            }
        }
        config.items.push_back(item);
    }
    if (existing) {
        for (const th::LayoutItem& old : existing->items) {
            if (std::find(keys.begin(), keys.end(), old.name) == keys.end()) config.items.push_back(old);
        }
    }
    // Through a temporary file: the theme engine may read sidebar.json at any pass, never half written.
    if (WriteFileAtomically(file, th::WriteLayout(config)) == WriteResult::Written) return true;
    error = "(sidebar.json could not be replaced)";
    return false;
}

// The main window's own state: Ampify's buttons, and which of them are in the "More" menu.
std::shared_ptr<WindowContext> MainWindow(UiService::Shared& shared) {
    std::lock_guard<std::mutex> lock(shared.mutex);
    for (const auto& context : shared.windows) {
        if (context->role == WindowRole::Main) return context;
    }
    return nullptr;
}

const PlacedControl* PlacedAs(const WindowContext* context, const xaml::FrameworkElement& element) {
    if (!context || !element) return nullptr;
    for (const auto& [key, placed] : context->placed) {
        if (placed.button && placed.button == element.try_as<controls::Button>()) return &placed;
    }
    return nullptr;
}

std::size_t InMoreMenu(const WindowContext& context) {
    return static_cast<std::size_t>(std::ranges::count_if(context.placed, [](const auto& item) { return item.second.folded; }));
}

controls::FontIcon Glyph(const winrt::hstring& glyph, double size) {
    auto icon = LoadKitXaml(std::wstring(L"<FontIcon ") + KitXmlns() + L" Foreground='{ThemeResource " + kInk + L"}'/>")
                    .as<controls::FontIcon>();
    icon.Glyph(glyph);
    icon.FontSize(size);
    return icon;
}

// Apple's own icons, characters of its font, drawn again; what is hidden in the element is left out.
std::vector<xaml::FrameworkElement> IconsUnder(const xaml::FrameworkElement& element) {
    std::vector<xaml::FrameworkElement> icons;
    VisitBreadthFirst(element, kPartsSearched, [&](const xaml::DependencyObject& node) {
        if (auto shown = node.try_as<xaml::UIElement>(); shown && shown != element && shown.Visibility() == xaml::Visibility::Collapsed) {
            return TreeStep::Past;
        }
        auto found = node.try_as<controls::FontIcon>();
        if (!found) return TreeStep::Into;
        controls::FontIcon icon = Glyph(found.Glyph(), found.FontSize());
        icon.FontFamily(found.FontFamily());
        icon.FontWeight(found.FontWeight());
        // The text it draws has the size and weight the button's style gave it.
        if (auto text = FindBreadthFirst<controls::TextBlock>(found, kPartsSearched, [](const auto&) { return true; })) {
            icon.FontSize(text.FontSize());
            icon.FontWeight(text.FontWeight());
        }
        icons.push_back(icon);
        return TreeStep::Past;
    });
    return icons;
}

// The playlist's cover or its icon as in the sidebar, else a note on a plain square.
xaml::FrameworkElement PictureOf(const OrderEntry& entry) {
    if (auto symbol = MakeAppleSymbol(entry.symbol, {kEntryIcon, kEntryWeight})) return symbol;
    auto cover = LoadKitXaml(std::wstring(L"<Border ") + KitXmlns() +
                             L" CornerRadius='4' Background='{ThemeResource SubtleFillColorSecondaryBrush}'/>")
                     .as<controls::Border>();
    cover.Width(kArtwork);
    cover.Height(kArtwork);
    if (media::ImageSource source = SidebarItemImage(entry.playlist, kArtwork * kArtworkScale)) {
        media::ImageBrush picture;
        picture.ImageSource(source);
        picture.Stretch(media::Stretch::UniformToFill);
        cover.Background(picture);
    } else {
        cover.Child(Glyph(L"\uE8D6", 12));  // a note
    }
    return cover;
}

// A button that shows a text instead of an icon ("55 %"), or that shows nothing Ampify can read.
xaml::FrameworkElement TextOf(const xaml::FrameworkElement& element, const std::string& label) {
    winrt::hstring text = Wide(label);
    if (auto block = FindBreadthFirst<controls::TextBlock>(element, kPartsSearched, [](const controls::TextBlock& found) { return !found.Text().empty(); })) {
        text = block.Text();
    }
    controls::TextBlock shown = MakeText(std::wstring(text), "caption", false);
    shown.TextWrapping(xaml::TextWrapping::NoWrap);
    shown.TextTrimming(xaml::TextTrimming::Clip);
    shown.MaxWidth(kBoardTile);
    return shown;
}

// What the board calls an entry: an element's button by the element's name (its own text can be a value, such as
// "55 %"), an unnamed control by its type without "Button" (AirPlayButton reads AirPlay), else what the entry says.
std::string ShownLabel(const OrderEntry& entry, const std::vector<uirender::ModEntry>& mods) {
    constexpr std::string_view kElementPrefix = own_ui::kPrefix;
    constexpr std::string_view kTypeEnd = "Button";
    if (entry.key.starts_with(kElementPrefix)) {
        const std::string id = entry.key.substr(kElementPrefix.size());
        for (const uirender::ModEntry& mod : mods) {
            if (mod.id == id) return mod.NameIn(i18n::Language());
        }
    }
    if (entry.label == entry.key && entry.key.ends_with(kTypeEnd) && entry.key.size() > kTypeEnd.size()) {
        return entry.key.substr(0, entry.key.size() - kTypeEnd.size());
    }
    return entry.label;
}

OrderBoard::Tile TileOf(Part part, const OrderEntry& entry, const PlacedControl* placed, const std::vector<uirender::ModEntry>& mods) {
    OrderBoard::Tile tile{entry.key, part == Part::Buttons ? ShownLabel(entry, mods) : entry.label, {}, placed && placed->clickable};
    if (part == Part::Playlists) {
        tile.icons.push_back(PictureOf(entry));
    } else if (placed && part == Part::Added) {
        tile.icons.push_back(SidebarIcon(placed->entry, false));
    } else if (placed && placed->hasIcon) {
        if (auto icon = MakeButtonIcon(placed->icon, kInk, IconLookOf(placed->button))) tile.icons.push_back(icon);
    } else if (entry.element) {
        tile.icons = IconsUnder(entry.element);
        if (part == Part::Entries && !tile.icons.empty()) {
            tile.icons.erase(tile.icons.begin() + 1, tile.icons.end());  // the others are the buttons an entry shows under the pointer
            tile.icons.front().as<controls::FontIcon>().FontSize(kEntryIcon);
        }
    }
    if (tile.icons.empty() && entry.element) tile.icons.push_back(TextOf(entry.element, tile.label));
    return tile;
}

// The group's state, held by the board's own handler.
struct OrderGroup {
    struct Row {
        Keys keys;   // every entry of the part in its order, hidden ones too
        Keys first;  // the order before any was chosen
    };
    UiService::Shared* shared = nullptr;
    std::weak_ptr<OrderBoard> board;
    std::array<Row, OrderBoard::kParts> rows;
    controls::Button reset{nullptr};
    xaml::FrameworkElement::SizeChanged_revoker barMoved;
};

// The button shows while an order is not Apple's.
void ShowReset(const OrderGroup& group) {
    const bool changed = std::ranges::any_of(group.rows, [](const OrderGroup::Row& row) { return Ordered(row.keys, row.first) != row.keys; });
    const bool shown = group.reset.Visibility() == xaml::Visibility::Visible;
    if (changed == shown) return;
    group.reset.Visibility(changed ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    if (changed) motion::Enter(group.reset, 0);
}

void Save(OrderGroup& group, std::size_t part, bool reset) {
    UiService::Shared& shared = *group.shared;
    const OrderKind& kind = kKinds[part];
    const Keys& keys = group.rows[part].keys;
    bool written = false;
    std::string error;
    if (!kind.setting) {
        // Apple's order is written out when Ampify moved the entries, so the sidebar takes it back now.
        written = WriteSidebar(shared, keys, !reset || !AppleSidebarOrder().empty(), error);
    } else {
        written = Settings::UpdateFile(shared.kit / kSettingsFile, kind.setting, reset ? std::string() : JoinOrder(keys), error);
        if (written) {
            kind.set(reset ? Keys{} : keys);
            kind.keep();
        }
    }
    shared.journal.Write(std::string("Settings: order of the ") + kind.journal + (reset ? " put back as it was" : " changed") +
                         (written ? "" : ", not written " + error));
}

void Moved(OrderGroup& group, Part part) {
    auto board = group.board.lock();
    if (!board) return;
    const auto index = static_cast<std::size_t>(part);
    group.rows[index].keys = Ordered(group.rows[index].keys, board->Order(part));
    Save(group, index, false);
    ShowReset(group);
}

void Reset(OrderGroup& group) {
    auto board = group.board.lock();
    if (!board) return;
    for (std::size_t index = 0; index < group.rows.size(); index++) {
        OrderGroup::Row& row = group.rows[index];
        const Keys first = Ordered(row.keys, row.first);
        if (first == row.keys) continue;
        row.keys = first;
        const auto part = static_cast<Part>(index);
        board->Arrange(part, UserOrder(board->Order(part), first));
        Save(group, index, true);
    }
    ShowReset(group);
}

// The group's title and its line on the left, the button on the right.
void PutResetBesideTitle(UiService::Shared& shared, const controls::StackPanel& whole, const std::shared_ptr<OrderGroup>& group) {
    group->reset = controls::Button();
    if (shared.probe.button) group->reset.Style(shared.probe.button);
    group->reset.Content(winrt::box_value(Wide(i18n::Text("order.reset"))));
    group->reset.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    group->reset.Margin({16, 0, 0, 0});
    group->reset.Visibility(xaml::Visibility::Collapsed);
    Name(group->reset, "AMPIFY_OrderReset", i18n::Text("order.reset"));
    group->reset.Click([weak = std::weak_ptr(group)](auto const&, auto const&) noexcept {
        try {
            if (auto group = weak.lock()) Reset(*group);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
    controls::StackPanel words;
    words.Spacing(whole.Spacing());
    while (whole.Children().Size() > 1) {
        xaml::UIElement line = whole.Children().GetAt(0);
        whole.Children().RemoveAt(0);
        words.Children().Append(line);
    }
    controls::Grid heading;
    for (const xaml::GridUnitType unit : {xaml::GridUnitType::Star, xaml::GridUnitType::Auto}) {
        controls::ColumnDefinition column;
        column.Width({1, unit});
        heading.ColumnDefinitions().Append(column);
    }
    controls::Grid::SetColumn(group->reset, 1);
    heading.Children().Append(words);
    heading.Children().Append(group->reset);
    whole.Children().InsertAt(0, heading);
}

}  // namespace

void AddOrderGroup(UiService::Shared& shared, SettingsNav& nav) {
    controls::StackPanel rows = AddSettingsGroup(shared, nav, "Order", "order.title", "order.help");
    auto whole = nav.groups.back().whole.as<controls::StackPanel>();
    auto card = whole.Children().GetAt(whole.Children().Size() - 1).as<controls::Border>();
    card.Padding({});
    auto group = std::make_shared<OrderGroup>();
    group->shared = &shared;
    PutResetBesideTitle(shared, whole, group);

    std::shared_ptr<WindowContext> window = MainWindow(shared);
    auto board = std::make_shared<OrderBoard>([group](Part part) { Moved(*group, part); },
                                              [weak = std::weak_ptr(window)]() -> std::size_t {
                                                  auto live = weak.lock();
                                                  return live ? InMoreMenu(*live) : 0;
                                              });
    group->board = board;
    board->Build(std::max(0.0, card.CornerRadius().TopLeft - card.BorderThickness().Left));
    const std::vector<uirender::ModEntry> mods = uirender::ListMods(shared.kit);
    for (std::size_t index = 0; index < kKinds.size(); index++) {
        const auto part = static_cast<Part>(index);
        std::vector<OrderBoard::Tile> tiles;
        for (const OrderEntry& entry : kKinds[index].entries()) {
            group->rows[index].keys.push_back(entry.key);
            const PlacedControl* placed = PlacedAs(window.get(), entry.element);
            const bool hidden = entry.element && entry.element.Visibility() == xaml::Visibility::Collapsed;
            if (!hidden || (placed && placed->folded)) tiles.push_back(TileOf(part, entry, placed, mods));
        }
        group->rows[index].first = kKinds[index].first();
        if (group->rows[index].first.empty()) group->rows[index].first = group->rows[index].keys;
        board->Fill(part, std::move(tiles));
    }
    ShowReset(*group);
    // The bar of the window folds buttons or gives them back: the board follows.
    if (xaml::FrameworkElement toggles = window ? window->songToggles.get() : nullptr) {
        group->barMoved = toggles.SizeChanged(winrt::auto_revoke, [weak = std::weak_ptr(board)](auto const&, auto const&) noexcept {
            try {
                if (auto board = weak.lock()) board->Refresh();
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    }
    Name(board->Root(), "AMPIFY_OrderBoard", i18n::Text("order.title"));
    AddSettingsRow(nav, rows, board->Root(),
                   {i18n::Text("order.title") + " " + i18n::Text("order.sidebar") + " " + i18n::Text("order.playbar"),
                    i18n::Text("order.help") + " " + i18n::Text("order.playlists")});
    nav.order = board;
}

}  // namespace ampify::win::ui_service_detail

#endif  // AMPIFY_WITH_XAML
