#pragma once
// The board on which the user puts Apple Music's entries, playlists and buttons in order (core/ui/order_board.hpp says
// where everything stands): their own icons in a small Apple Music window, each dragged within its part, or moved with
// the arrow keys. What the order is read from and written to is the page's (ui_service_order.cpp).

#if defined(AMPIFY_WITH_XAML)

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "../../core/ui/order_board.hpp"

namespace ampify::win {

class OrderBoard : public std::enable_shared_from_this<OrderBoard> {
public:
    enum class Part { Entries, Added, Playlists, Buttons };
    static constexpr std::size_t kParts = 4;

    struct Tile {
        std::string key;
        std::string label;
        std::vector<winrt::Microsoft::UI::Xaml::FrameworkElement> icons;
        bool folds = false;  // BoardButton::folds
    };
    using Keys = std::vector<std::string>;

    // `moved` runs once the user moved a tile of a part; `folded` says how many buttons the real bar has in its menu.
    OrderBoard(std::function<void(Part)> moved, std::function<std::size_t()> folded);
    // Its controls reach the board through a weak pointer: they are made once it is shared.
    void Build(double cornerRadius);

    void Fill(Part part, std::vector<Tile> tiles);
    winrt::Microsoft::UI::Xaml::FrameworkElement Root() const { return m_root; }
    Keys Order(Part part) const;
    // Puts a part in the order of `indices` (UserOrder), its tiles sliding to their places.
    void Arrange(Part part, const std::vector<std::size_t>& indices);
    // The real bar folded or gave back a button.
    void Refresh();

private:
    struct Piece {
        Tile tile;
        Part part = Part::Entries;
        winrt::Microsoft::UI::Xaml::Controls::Button button{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::Border face{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::StackPanel icons{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::TextBlock label{nullptr};
        winrt::Microsoft::UI::Xaml::FrameworkElement grip{nullptr};
        BoardBox box;
        bool named = true;  // a row with its name, else a button of the bar
    };
    using Pieces = std::vector<std::shared_ptr<Piece>>;
    struct Drag {
        std::shared_ptr<Piece> piece;  // null: nothing is held
        bool moving = false;           // past the first pixels: a drag, no longer a click
        Pieces before;                 // for Escape
        winrt::Windows::Foundation::Point start{};
        winrt::Windows::Foundation::Point grab{};  // where the tile is held, from its corner
        double y = 0;                              // the pointer's, in the playlists' part
    };

    Pieces& Of(Part part) { return m_parts[static_cast<std::size_t>(part)]; }
    const Pieces& Of(Part part) const { return m_parts[static_cast<std::size_t>(part)]; }
    OrderBoardAsk Ask() const;
    void Lay(bool slide);
    void PlacePiece(Piece& piece, const BoardBox& box, bool named, bool slide);
    void Shape(Piece& piece, bool named);
    void Say(Part part);
    void MakePiece(const std::shared_ptr<Piece>& piece);
    std::size_t IndexOf(const Piece& piece) const;
    void Press(const std::shared_ptr<Piece>& piece, const winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs& args);
    void Move(const winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs& args);
    void Follow(winrt::Windows::Foundation::Point point);
    void ScrollList();
    void Drop(bool keep);
    bool Key(const std::shared_ptr<Piece>& piece, winrt::Windows::System::VirtualKey key);
    void Settle();

    std::function<void(Part)> m_moved;
    std::function<std::size_t()> m_folded;
    double m_width = 0;
    std::size_t m_inMenu = 0;  // the buttons the real bar had in its menu at the last Lay
    std::array<Pieces, kParts> m_parts;
    Drag m_drag;
    std::optional<Part> m_keyed;  // moved by an arrow still down: told once it is let go
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_scrolling{nullptr};

    winrt::Microsoft::UI::Xaml::Controls::Grid m_root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Canvas m_stage{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer m_list{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Canvas m_listStage{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_listTitle{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_side{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_bar{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_divider{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_menu{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_menuTail{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_cover{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_songLines{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_transport{nullptr};
    winrt::Microsoft::UI::Xaml::FrameworkElement m_more{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border m_hole{nullptr};      // where the held tile will stand
    winrt::Microsoft::UI::Xaml::Controls::Border m_listHole{nullptr};  // the same among the playlists
    winrt::Microsoft::UI::Xaml::Controls::Border m_lift{nullptr};      // behind the held tile, in it while it is held
    winrt::Microsoft::UI::Xaml::Controls::Border m_tag{nullptr};       // its name, over a button held in the bar
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tagText{nullptr};
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
