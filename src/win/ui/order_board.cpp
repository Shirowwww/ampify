#include <windows.h>
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include "order_board.hpp"

#if defined(AMPIFY_WITH_XAML)

#include <algorithm>
#include <cmath>
#include <limits>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "../../core/base/i18n.hpp"
#include "../../core/base/text_util.hpp"
#include "../xaml/xaml_chrome.hpp"
#include "../xaml/xaml_ending.hpp"
#include "ui_motion.hpp"
#include "ui_renderer.hpp"
#include "ui_renderer_detail.hpp"

namespace ampify::win {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace automation = xaml::Automation;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::System::VirtualKey;

constexpr double kDragStart = 4;       // pixels: less is a click whose hand shook
constexpr double kIconInset = 6;       // before a row's icon
constexpr double kIconColumn = 26;     // the icons of a column stand on one axis, whatever their width
constexpr double kIconToName = 10;
constexpr double kScrollEdge = 28;     // a playlist held that close to an end of its part scrolls it
constexpr double kScrollStep = 7;      // each time
constexpr auto kScrollEvery = std::chrono::milliseconds(16);
constexpr int32_t kHeldIndex = 10;     // over every other tile
constexpr double kHoleTint = 0.14;

xaml::CornerRadius Round(double radius) { return {radius, radius, radius, radius}; }

void Put(const xaml::FrameworkElement& element, const BoardBox& box) {
    controls::Canvas::SetLeft(element, box.x);
    controls::Canvas::SetTop(element, box.y);
    element.Width(std::max(0.0, box.width));
    element.Height(std::max(0.0, box.height));
}

void Show(const xaml::UIElement& element, bool shown) {
    element.Visibility(shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
}

// The mark of what can be dragged, at the end of a row under the pointer: a name has the whole row the rest of the time.
void ShowGrip(const xaml::FrameworkElement& grip, bool shown) {
    Show(grip, shown);
    grip.Opacity(shown ? 1 : 0);
}

// {ThemeResource}: a theme chosen higher on the page changes the board's colours too.
controls::Border Box(const wchar_t* background, const wchar_t* line = nullptr, xaml::Thickness lines = {}) {
    std::wstring text = std::wstring(L"<Border ") + KitXmlns();
    if (background) text += std::wstring(L" Background='{ThemeResource ") + background + L"}'";
    if (line) text += std::wstring(L" BorderBrush='{ThemeResource ") + line + L"}'";
    auto box = LoadKitXaml(text + L"/>").as<controls::Border>();
    if (line) box.BorderThickness(lines);
    return box;
}

controls::FontIcon Symbol(const wchar_t* glyph, double size, const wchar_t* brush) {
    auto icon = LoadKitXaml(std::wstring(L"<FontIcon ") + KitXmlns() + L" FontFamily='Segoe Fluent Icons,Segoe MDL2 Assets'" +
                            L" Foreground='{ThemeResource " + brush + L"}'/>")
                    .as<controls::FontIcon>();
    icon.Glyph(glyph);
    icon.FontSize(size);
    return icon;
}

// Where the held tile will stand: an outline in the accent, faintly filled with it.
controls::Border Hole() {
    controls::Border hole = Box(nullptr, L"AccentFillColorDefaultBrush", {1.5, 1.5, 1.5, 1.5});
    hole.CornerRadius(Round(5));
    controls::Border tint = Box(L"AccentFillColorDefaultBrush");
    tint.Opacity(kHoleTint);
    hole.Child(tint);
    hole.IsHitTestVisible(false);
    Show(hole, false);
    return hole;
}

controls::Button TileButton() {
    return xaml::Markup::XamlReader::Load(
               L"<Button xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
               L"xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml' Padding='0' MinWidth='0' MinHeight='0' "
               L"CornerRadius='5' BorderThickness='0' HorizontalContentAlignment='Stretch' "
               L"VerticalContentAlignment='Stretch'>" +
               SubtleButtonResources() + L"</Button>")
        .as<controls::Button>();
}

}  // namespace

OrderBoard::OrderBoard(std::function<void(Part)> moved, std::function<std::size_t()> folded)
    : m_moved(std::move(moved)), m_folded(std::move(folded)) {}

void OrderBoard::Build(double cornerRadius) {
    const wchar_t* line = L"DividerStrokeColorDefaultBrush";
    m_root = controls::Grid();
    m_stage = controls::Canvas();
    m_root.Children().Append(m_stage);
    auto stand = [this](const xaml::FrameworkElement& element) {
        element.IsHitTestVisible(false);
        m_stage.Children().Append(element);
    };

    m_side = Box(L"SubtleFillColorSecondaryBrush", line, {0, 0, 1, 0});
    m_side.CornerRadius({cornerRadius, 0, 0, 0});
    m_bar = Box(L"SubtleFillColorSecondaryBrush", line, {0, 1, 0, 0});
    m_bar.CornerRadius({0, 0, cornerRadius, cornerRadius});
    m_divider = Box(line);
    m_cover = Box(L"SubtleFillColorSecondaryBrush");
    m_cover.CornerRadius(Round(4));
    m_cover.Child(Symbol(L"\uE8D6", 14, L"TextFillColorDisabledBrush"));  // a note, as an empty bar of Apple's
    m_songLines = controls::StackPanel();
    m_songLines.Spacing(6);
    for (double width : {52.0, 34.0}) {
        controls::Border bar = Box(L"SubtleFillColorSecondaryBrush");
        bar.Width(width);
        bar.Height(6);
        bar.CornerRadius(Round(3));
        bar.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        m_songLines.Children().Append(bar);
    }
    m_transport = controls::StackPanel();
    m_transport.Orientation(controls::Orientation::Horizontal);
    m_transport.Spacing(16);
    for (const wchar_t* glyph : {L"\uEB9E", L"\uF5B0", L"\uEB9D"}) {  // rewind, play, fast forward
        m_transport.Children().Append(Symbol(glyph, 14, L"TextFillColorDisabledBrush"));
    }
    m_more = Symbol(L"\uE712", 16, L"TextFillColorPrimaryBrush");
    for (const xaml::FrameworkElement& element :
         std::initializer_list<xaml::FrameworkElement>{m_side, m_bar, m_divider, m_cover, m_songLines, m_transport, m_more}) {
        stand(element);
    }

    m_listTitle = MakeText(std::wstring(Wide(i18n::Text("order.playlists"))), "caption", true);
    stand(m_listTitle);
    m_list = controls::ScrollViewer();
    m_list.HorizontalScrollMode(controls::ScrollMode::Disabled);
    m_list.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    m_listStage = controls::Canvas();
    m_listStage.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    m_listStage.VerticalAlignment(xaml::VerticalAlignment::Top);
    m_list.Content(m_listStage);
    m_stage.Children().Append(m_list);

    m_menu = Box(L"SolidBackgroundFillColorQuinaryBrush", L"SurfaceStrokeColorFlyoutBrush", {1, 1, 1, 1});
    m_menu.CornerRadius(Round(8));
    controls::TextBlock heading = MakeText(std::wstring(Wide(i18n::Text("order.more"))), "caption", true);
    heading.Margin({15, 8, 8, 0});
    heading.TextWrapping(xaml::TextWrapping::NoWrap);
    heading.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    m_menu.Child(heading);
    m_menuTail = Box(L"SolidBackgroundFillColorQuinaryBrush", L"SurfaceStrokeColorFlyoutBrush", {0, 0, 1, 1});
    media::RotateTransform turned;
    turned.Angle(45);
    m_menuTail.RenderTransform(turned);
    m_menuTail.RenderTransformOrigin({0.5f, 0.5f});
    stand(m_menu);
    stand(m_menuTail);

    m_hole = Hole();
    m_listHole = Hole();
    m_lift = Box(L"ControlSolidFillColorDefaultBrush", L"SurfaceStrokeColorFlyoutBrush", {1, 1, 1, 1});
    m_lift.CornerRadius(Round(5));
    controls::Grid::SetColumnSpan(m_lift, 3);
    m_stage.Children().Append(m_hole);
    m_listStage.Children().Append(m_listHole);
    m_tag = Box(L"SolidBackgroundFillColorQuinaryBrush", L"SurfaceStrokeColorFlyoutBrush", {1, 1, 1, 1});
    m_tag.CornerRadius(Round(4));
    m_tag.Padding({8, 3, 8, 4});
    m_tagText = MakeText(L"", "caption", false);
    m_tag.Child(m_tagText);
    controls::Canvas::SetZIndex(m_tag, kHeldIndex + 1);
    Show(m_tag, false);
    stand(m_tag);

    m_root.SizeChanged([weak = weak_from_this()](IInspectable const&, xaml::SizeChangedEventArgs const& args) noexcept {
        try {
            auto board = weak.lock();
            if (!board || std::abs(args.NewSize().Width - board->m_width) < 0.5) return;
            board->m_width = args.NewSize().Width;
            board->Lay(false);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

void OrderBoard::Fill(Part part, std::vector<Tile> tiles) {
    for (Tile& tile : tiles) {
        auto piece = std::make_shared<Piece>();
        piece->tile = std::move(tile);
        piece->part = part;
        MakePiece(piece);
        (part == Part::Playlists ? m_listStage : m_stage).Children().Append(piece->button);
        Of(part).push_back(piece);
    }
    Say(part);
    if (m_width > 0) Lay(false);
}

void OrderBoard::MakePiece(const std::shared_ptr<Piece>& piece) {
    piece->button = TileButton();
    piece->button.ManipulationMode(xaml::Input::ManipulationModes::None);  // a finger drags the tile, not the page
    automation::AutomationProperties::SetName(piece->button, Wide(piece->tile.label));
    automation::AutomationProperties::SetHelpText(piece->button, Wide(i18n::Text("order.keys")));
    automation::AutomationProperties::SetAutomationId(piece->button, Wide("AMPIFY_OrderTile_" + piece->tile.key));

    piece->face = controls::Border();
    piece->face.CornerRadius(Round(5));
    controls::Grid inside;
    for (const xaml::GridLength width : {xaml::GridLength{1, xaml::GridUnitType::Auto}, xaml::GridLength{1, xaml::GridUnitType::Star},
                                         xaml::GridLength{1, xaml::GridUnitType::Auto}}) {
        controls::ColumnDefinition column;
        column.Width(width);
        inside.ColumnDefinitions().Append(column);
    }
    piece->icons = controls::StackPanel();
    piece->icons.Orientation(controls::Orientation::Horizontal);
    piece->icons.Spacing(18);
    piece->icons.VerticalAlignment(xaml::VerticalAlignment::Center);
    for (const xaml::FrameworkElement& icon : piece->tile.icons) {
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        icon.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        piece->icons.Children().Append(icon);
    }
    piece->label = MakeText(std::wstring(Wide(piece->tile.label)), "body", false);
    piece->label.TextWrapping(xaml::TextWrapping::NoWrap);
    piece->label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    piece->label.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(piece->label, 1);
    piece->grip = Symbol(L"\uE76F", 14, L"TextFillColorSecondaryBrush");
    piece->grip.Margin({6, 0, 8, 0});
    ShowGrip(piece->grip, false);
    controls::Grid::SetColumn(piece->grip, 2);
    inside.Children().Append(piece->icons);
    inside.Children().Append(piece->label);
    inside.Children().Append(piece->grip);
    piece->face.Child(inside);
    piece->button.Content(piece->face);
    Shape(*piece, true);

    // The board holds the tiles, whose handlers must not hold it back.
    std::weak_ptr<OrderBoard> weak = weak_from_this();
    std::weak_ptr<Piece> of = piece;
    auto with = [weak, of](auto&& act) noexcept {
        try {
            auto board = weak.lock();
            auto piece = of.lock();
            if (board && piece) act(*board, piece);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    };
    using xaml::Input::PointerRoutedEventArgs;
    // A button marks the press and the release as handled: they are asked for all the same.
    piece->button.AddHandler(xaml::UIElement::PointerPressedEvent(),
                             winrt::box_value(xaml::Input::PointerEventHandler([with](IInspectable const&, PointerRoutedEventArgs const& args) noexcept {
                                 with([&](OrderBoard& board, const std::shared_ptr<Piece>& piece) { board.Press(piece, args); });
                             })),
                             true);
    piece->button.AddHandler(xaml::UIElement::PointerReleasedEvent(),
                             winrt::box_value(xaml::Input::PointerEventHandler([with](IInspectable const&, PointerRoutedEventArgs const&) noexcept {
                                 with([](OrderBoard& board, const std::shared_ptr<Piece>&) { board.Drop(true); });
                             })),
                             true);
    piece->button.PointerMoved([with](IInspectable const&, PointerRoutedEventArgs const& args) noexcept {
        with([&](OrderBoard& board, const std::shared_ptr<Piece>&) { board.Move(args); });
    });
    piece->button.PointerCaptureLost([with](IInspectable const&, PointerRoutedEventArgs const&) noexcept {
        with([](OrderBoard& board, const std::shared_ptr<Piece>&) { board.Drop(true); });
    });
    piece->button.PointerEntered([with](IInspectable const&, PointerRoutedEventArgs const&) noexcept {
        with([](OrderBoard& board, const std::shared_ptr<Piece>& piece) {
            if (board.m_drag.piece || !piece->named) return;
            const bool cut = piece->label.IsTextTrimmed();
            controls::ToolTipService::SetToolTip(piece->button, cut ? winrt::box_value(Wide(piece->tile.label)) : nullptr);
            ShowGrip(piece->grip, true);
        });
    });
    piece->button.PointerExited([with](IInspectable const&, PointerRoutedEventArgs const&) noexcept {
        with([](OrderBoard& board, const std::shared_ptr<Piece>& piece) {
            if (board.m_drag.piece != piece) ShowGrip(piece->grip, false);
        });
    });
    piece->button.AddHandler(xaml::UIElement::KeyDownEvent(),
                             winrt::box_value(xaml::Input::KeyEventHandler([with](IInspectable const&, xaml::Input::KeyRoutedEventArgs const& args) noexcept {
                                 with([&](OrderBoard& board, const std::shared_ptr<Piece>& piece) {
                                     if (board.Key(piece, args.Key())) args.Handled(true);
                                 });
                             })),
                             true);
    piece->button.AddHandler(xaml::UIElement::KeyUpEvent(),
                             winrt::box_value(xaml::Input::KeyEventHandler([with](IInspectable const&, xaml::Input::KeyRoutedEventArgs const&) noexcept {
                                 with([](OrderBoard& board, const std::shared_ptr<Piece>&) { board.Settle(); });
                             })),
                             true);
    piece->button.LostFocus([with](IInspectable const&, xaml::RoutedEventArgs const&) noexcept {  // the key comes up elsewhere
        with([](OrderBoard& board, const std::shared_ptr<Piece>&) { board.Settle(); });
    });
}

// A row shows one icon and the name; a button of the bar its icons alone, the name in a tooltip.
void OrderBoard::Shape(Piece& piece, bool named) {
    piece.named = named;
    for (uint32_t index = 0; index < piece.icons.Children().Size(); index++) Show(piece.icons.Children().GetAt(index), !named || index == 0);
    controls::Grid::SetColumnSpan(piece.icons, named ? 1 : 3);
    piece.icons.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    piece.icons.Width(named ? kIconColumn : std::numeric_limits<double>::quiet_NaN());
    piece.icons.Margin(named ? xaml::Thickness{kIconInset, 0, kIconToName, 0} : xaml::Thickness{});
    Show(piece.label, named);
    if (!named) ShowGrip(piece.grip, false);
    controls::ToolTipService::SetToolTip(piece.button, named ? nullptr : winrt::box_value(Wide(piece.tile.label)));
}

OrderBoardAsk OrderBoard::Ask() const {
    OrderBoardAsk ask;
    ask.width = m_width;
    ask.entries = Of(Part::Entries).size();
    ask.added = Of(Part::Added).size();
    ask.playlists = Of(Part::Playlists).size();
    for (const auto& piece : Of(Part::Buttons)) {
        ask.buttons.push_back({std::max(1, static_cast<int>(piece->tile.icons.size())), piece->tile.folds});
    }
    ask.folded = m_folded ? m_folded() : 0;
    return ask;
}

void OrderBoard::PlacePiece(Piece& piece, const BoardBox& box, bool named, bool slide) {
    const BoardBox before = std::exchange(piece.box, box);
    if (named != piece.named) Shape(piece, named);
    if (m_drag.moving && m_drag.piece.get() == &piece) {  // it stays under the pointer: its place shows as a hole
        piece.button.Width(box.width);
        piece.button.Height(box.height);
        Put(piece.part == Part::Playlists ? m_listHole : m_hole, box);
        return;
    }
    Put(piece.button, box);
    if (slide && before.width > 0 && before != box) {
        motion::Slide(piece.button, static_cast<float>(before.x - box.x), static_cast<float>(before.y - box.y));
    }
}

void OrderBoard::Lay(bool slide) {
    const OrderBoardAsk ask = Ask();
    const OrderBoardPlan plan = PlanOrderBoard(ask);
    m_inMenu = ask.folded;
    m_stage.Height(plan.height);
    Put(m_side, plan.side);
    Put(m_bar, plan.bar);
    Show(m_divider, plan.divider > 0);
    Put(m_divider, {plan.side.x + 2 * kBoardPad, plan.divider, plan.side.width - 4 * kBoardPad, 1});
    const double barMiddle = plan.bar.y + plan.bar.height / 2;
    Put(m_cover, {kBoardPad, barMiddle - kBoardTile / 2, kBoardTile, kBoardTile});
    Show(m_songLines, plan.songLines > 0);
    Put(m_songLines, {kBoardPad + kBoardSong, barMiddle - 9, plan.songLines, 18});
    Show(m_transport, plan.transport > 0);
    Put(m_transport, {plan.transport, barMiddle - 8, kBoardTransport, 16});

    const bool menu = plan.menu.width > 0;
    for (const xaml::FrameworkElement& element : std::initializer_list<xaml::FrameworkElement>{m_menu, m_menuTail, m_more}) Show(element, menu);
    if (menu) {
        constexpr double kTail = 10;
        Put(m_menu, plan.menu);
        Put(m_menuTail, {plan.more.x + plan.more.width / 2 - kTail / 2, plan.menu.y + plan.menu.height - kTail / 2 - 1, kTail, kTail});
        Put(m_more, plan.more);
    }
    const bool list = plan.list.width > 0;
    Show(m_listTitle, list);
    Show(m_list, list);
    if (list) {
        Put(m_listTitle, {plan.list.x + kIconInset, plan.list.y - kBoardHeading + 6, plan.list.width - kIconInset, 18});
        Put(m_list, plan.list);
        m_listStage.Width(plan.list.width);
        m_listStage.Height(BoardColumnHeight(ask.playlists));
    }

    const auto place = [&](Part part, const std::vector<BoardBox>& boxes) {
        const Pieces& pieces = Of(part);
        for (std::size_t index = 0; index < pieces.size() && index < boxes.size(); index++) {
            PlacePiece(*pieces[index], boxes[index], part != Part::Buttons || plan.inMenu[index], slide);
        }
    };
    place(Part::Entries, plan.entries);
    place(Part::Added, plan.added);
    place(Part::Playlists, plan.playlists);
    place(Part::Buttons, plan.buttons);
}

// Tab goes through the tiles in their order, and a screen reader says each one's place.
void OrderBoard::Say(Part part) {
    const Pieces& pieces = Of(part);
    for (std::size_t index = 0; index < pieces.size(); index++) {
        const auto place = static_cast<int32_t>(index);
        pieces[index]->button.TabIndex(static_cast<int32_t>(part) * 1000 + place);
        automation::AutomationProperties::SetPositionInSet(pieces[index]->button, place + 1);
        automation::AutomationProperties::SetSizeOfSet(pieces[index]->button, static_cast<int32_t>(pieces.size()));
    }
}

OrderBoard::Keys OrderBoard::Order(Part part) const {
    Keys keys;
    for (const auto& piece : Of(part)) keys.push_back(piece->tile.key);
    return keys;
}

void OrderBoard::Arrange(Part part, const std::vector<std::size_t>& indices) {
    Drop(false);
    Pieces& pieces = Of(part);
    if (indices.size() != pieces.size()) return;
    Pieces arranged;
    for (std::size_t index : indices) arranged.push_back(pieces[index]);
    pieces = std::move(arranged);
    Say(part);
    Lay(true);
}

void OrderBoard::Refresh() {
    if (m_width > 0 && !m_drag.piece && m_folded && m_folded() != m_inMenu) Lay(true);
}

std::size_t OrderBoard::IndexOf(const Piece& piece) const {
    const Pieces& pieces = Of(piece.part);
    return static_cast<std::size_t>(std::ranges::find(pieces, &piece, &std::shared_ptr<Piece>::get) - pieces.begin());
}

void OrderBoard::Press(const std::shared_ptr<Piece>& piece, const xaml::Input::PointerRoutedEventArgs& args) {
    if (m_drag.piece || Of(piece->part).size() < 2) return;
    const auto point = args.GetCurrentPoint(piece->part == Part::Playlists ? m_listStage : m_stage);
    if (!point.Properties().IsLeftButtonPressed()) return;
    piece->button.CapturePointer(args.Pointer());
    m_drag = {piece, false, Of(piece->part), point.Position(),
              {static_cast<float>(point.Position().X - piece->box.x), static_cast<float>(point.Position().Y - piece->box.y)}};
}

void OrderBoard::Move(const xaml::Input::PointerRoutedEventArgs& args) {
    if (!m_drag.piece) return;
    Piece& piece = *m_drag.piece;
    const bool playlist = piece.part == Part::Playlists;
    const Point point = args.GetCurrentPoint(playlist ? m_listStage : m_stage).Position();
    if (!m_drag.moving) {
        if (std::hypot(point.X - m_drag.start.X, point.Y - m_drag.start.Y) < kDragStart) return;
        m_drag.moving = true;
        controls::Canvas::SetZIndex(piece.button, kHeldIndex);
        piece.face.Child().as<controls::Grid>().Children().InsertAt(0, m_lift);
        ShowGrip(piece.grip, piece.named);
        controls::ToolTipService::SetToolTip(piece.button, nullptr);
        const controls::Border& hole = playlist ? m_listHole : m_hole;
        Put(hole, piece.box);
        Show(hole, true);
    }
    if (playlist) {
        m_drag.y = args.GetCurrentPoint(m_list).Position().Y;
        if (!m_scrolling) {
            m_scrolling = m_root.DispatcherQueue().CreateTimer();
            m_scrolling.Interval(kScrollEvery);
            OnUiTick(m_scrolling, [weak = weak_from_this()](auto const&, auto const&) {
                if (auto board = weak.lock()) board->ScrollList();
            });
        }
        if (!m_scrolling.IsRunning()) m_scrolling.Start();
    }
    Follow(point);
}

// The held tile under the pointer, and the others out of the place it would take.
void OrderBoard::Follow(Point point) {
    const std::shared_ptr<Piece> piece = m_drag.piece;
    const std::size_t from = IndexOf(*piece);
    std::size_t to = from;
    if (piece->part == Part::Buttons) {
        to = BoardButtonPlace(Ask(), from, point.X, point.Y);
    } else {
        std::vector<BoardBox> rows;
        for (const auto& other : Of(piece->part)) rows.push_back(other->box);
        to = BoardRowAt(rows, point.Y);
    }
    if (to != from) {
        const bool named = piece->named;
        Of(piece->part) = BoardMoved(Of(piece->part), from, to);
        Lay(true);
        if (piece->named != named) {  // out of the menu or into it: another size, held by its icon
            controls::ToolTipService::SetToolTip(piece->button, nullptr);
            m_drag.grab = {static_cast<float>(piece->named ? kIconInset + kIconColumn / 2 : piece->box.width / 2),
                           static_cast<float>(piece->box.height / 2)};
        }
    }
    xaml::VisualStateManager::GoToState(piece->button, L"PointerOver", false);  // pressed, a button pales
    const double x = piece->part == Part::Playlists ? piece->box.x : point.X - m_drag.grab.X;
    const double y = point.Y - m_drag.grab.Y;
    controls::Canvas::SetLeft(piece->button, x);
    controls::Canvas::SetTop(piece->button, y);
    Show(m_tag, !piece->named);
    if (!piece->named) {
        m_tagText.Text(Wide(piece->tile.label));
        constexpr float kAny = std::numeric_limits<float>::infinity();
        m_tag.Measure({kAny, kAny});
        const double width = m_tag.DesiredSize().Width;
        controls::Canvas::SetLeft(m_tag, std::clamp(x + (piece->box.width - width) / 2, 0.0, std::max(0.0, m_width - width)));
        controls::Canvas::SetTop(m_tag, y - m_tag.DesiredSize().Height - 6);
    }
}

// A playlist held at an end of its part: the list goes on under it.
void OrderBoard::ScrollList() {
    if (!m_drag.piece || !m_drag.moving) return;
    const double height = m_list.ViewportHeight();
    const double step = m_drag.y < kScrollEdge ? -kScrollStep : m_drag.y > height - kScrollEdge ? kScrollStep : 0;
    const double offset = std::clamp(m_list.VerticalOffset() + step, 0.0, m_list.ScrollableHeight());
    if (step == 0 || offset == m_list.VerticalOffset()) return;
    m_list.ChangeView(nullptr, offset, nullptr, true);
    Follow({0, static_cast<float>(m_drag.y + offset)});
}

// The held tile goes to its place; without `keep`, everything goes back where it was when it was taken.
void OrderBoard::Drop(bool keep) {
    if (!m_drag.piece) return;
    const Drag drag = std::exchange(m_drag, {});  // first: letting go of the pointer comes back here
    if (!drag.moving) return;
    if (m_scrolling) m_scrolling.Stop();
    Piece& piece = *drag.piece;
    const Part part = piece.part;
    Show(m_hole, false);
    Show(m_listHole, false);
    Show(m_tag, false);
    piece.face.Child().as<controls::Grid>().Children().RemoveAt(0);  // m_lift
    ShowGrip(piece.grip, false);
    const bool moved = Of(part) != drag.before;
    if (!keep) Of(part) = drag.before;
    const double x = controls::Canvas::GetLeft(piece.button);
    const double y = controls::Canvas::GetTop(piece.button);
    Lay(true);
    Shape(piece, piece.named);  // its tooltip again
    motion::Slide(piece.button, static_cast<float>(x - piece.box.x), static_cast<float>(y - piece.box.y));
    controls::Canvas::SetZIndex(piece.button, 0);
    piece.button.ReleasePointerCaptures();
    if (!keep || !moved) return;
    Say(part);
    if (m_moved) m_moved(part);
}

bool OrderBoard::Key(const std::shared_ptr<Piece>& piece, VirtualKey key) {
    if (m_drag.piece) {
        if (key != VirtualKey::Escape) return false;
        Drop(false);
        return true;
    }
    const bool back = key == VirtualKey::Up || key == VirtualKey::Left;
    if (!back && key != VirtualKey::Down && key != VirtualKey::Right) return false;
    const std::size_t from = IndexOf(*piece);
    if (back ? from == 0 : from + 1 >= Of(piece->part).size()) return true;  // the arrows do not leave the board
    Of(piece->part) = BoardMoved(Of(piece->part), from, back ? from - 1 : from + 1);
    Say(piece->part);
    Lay(true);
    piece->button.StartBringIntoView();
    m_keyed = piece->part;
    return true;
}

// An arrow held down repeats some thirty times a second: the order is written once, where the tile stops.
void OrderBoard::Settle() {
    const std::optional<Part> part = std::exchange(m_keyed, std::nullopt);
    if (part && m_moved) m_moved(*part);
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
