// Written against the C++/WinRT projection of Windows App SDK 1.8.
// The sizes that follow the width a node is given: a box or an image that keeps its proportions (`ratio`), and a grid
// that shows fewer columns in a narrow window (`minColumn`).

#if defined(AMPIFY_WITH_XAML)

#include "ui_renderer_detail.hpp"

namespace ampify::win {

namespace {

// Half a pixel: under it, the height is the one wanted, and setting it again would lay the page out for nothing.
constexpr double kSameSize = 0.5;

void KeepRatio(const xaml::FrameworkElement& element, double width, double ratio) {
    if (!(width > 0) || !(ratio > 0)) return;
    const double height = width / ratio;
    if (std::isnan(element.Height()) || std::abs(element.Height() - height) > kSameSize) element.Height(height);
}

void DefineCells(const controls::Grid& grid, int columns, int rows) {
    grid.ColumnDefinitions().Clear();
    grid.RowDefinitions().Clear();
    for (int i = 0; i < columns; i++) {
        controls::ColumnDefinition column;
        column.Width(xaml::GridLength{1.0, xaml::GridUnitType::Star});
        grid.ColumnDefinitions().Append(column);
    }
    for (int i = 0; i < rows; i++) {
        controls::RowDefinition row;
        row.Height(xaml::GridLength{1.0, xaml::GridUnitType::Auto});
        grid.RowDefinitions().Append(row);
    }
}

// Equal Star columns, as many as `width` takes, and Auto rows; each child in its cells. Those past `maxRows` are not
// shown, until a wider window makes room for them.
void LayCells(const controls::Grid& grid, GridCells& cells, double width) {
    const auto children = grid.Children();
    const int columns = uirender::FittingColumns(width, cells.most, cells.least, cells.gap);
    const std::vector<uirender::GridCell> places = uirender::GridPlaces(cells.spans, columns);
    int rows = 0;
    for (std::size_t index = 0; index < places.size(); index++) rows = std::max(rows, places[index].row + std::min(cells.spans[index], columns));
    if (cells.mostRows > 0) rows = std::min(rows, cells.mostRows);
    if (columns != cells.columns || rows != cells.rows) {
        DefineCells(grid, columns, rows);
        cells.columns = columns;
        cells.rows = rows;
    }
    for (std::uint32_t index = 0; index < children.Size() && index < places.size(); index++) {
        auto child = children.GetAt(index).try_as<xaml::FrameworkElement>();
        if (!child) continue;
        const uirender::GridCell at = places[index];
        const auto shown = at.row < rows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
        if (child.Visibility() != shown) child.Visibility(shown);
        if (controls::Grid::GetRow(child) != at.row) controls::Grid::SetRow(child, at.row);
        if (controls::Grid::GetColumn(child) != at.column) controls::Grid::SetColumn(child, at.column);
        const int span = std::min(cells.spans[index], columns);
        if (controls::Grid::GetColumnSpan(child) != span) controls::Grid::SetColumnSpan(child, span);
        if (controls::Grid::GetRowSpan(child) != span) controls::Grid::SetRowSpan(child, span);
    }
}

void FollowWidth(const controls::Grid& grid, const std::shared_ptr<GridCells>& cells) {
    grid.SizeChanged([cells](IInspectable const& sender, xaml::SizeChangedEventArgs const& args) noexcept {
        try {
            if (cells->least > 0) LayCells(sender.as<controls::Grid>(), *cells, args.NewSize().Width);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

}  // namespace

controls::Grid MakeCells(const std::vector<xaml::FrameworkElement>& children, int most, double least, double gap) {
    controls::Grid grid;
    auto cells = std::make_shared<GridCells>();
    cells->most = most;
    cells->least = least;
    cells->gap = gap;
    cells->spans.assign(children.size(), 1);
    grid.ColumnSpacing(gap);
    grid.RowSpacing(gap);
    for (const xaml::FrameworkElement& child : children) grid.Children().Append(child);
    LayCells(grid, *cells, 0);
    FollowWidth(grid, cells);
    return grid;
}

void KeepProportions(const xaml::FrameworkElement& element, double ratio) {
    element.SizeChanged([ratio](IInspectable const& sender, xaml::SizeChangedEventArgs const& args) noexcept {
        try {
            KeepRatio(sender.as<xaml::FrameworkElement>(), args.NewSize().Width, ratio);
        } catch (...) {
            // A handler runs inside Apple Music's XAML frame: nothing may escape it.
        }
    });
}

// The height a box or an image is given: its own, or with a `ratio` the one its width asks for, now and at each change
// of that width.
double XamlRenderer::HeightOf(Mounted& mounted, const RenderNode& node) {
    const double ratio = node.Number("ratio", 0);
    if (mounted.ratio) *mounted.ratio = ratio;
    if (!(ratio > 0)) return node.Number("height", kAuto);
    xaml::FrameworkElement element = mounted.outer;
    if (!mounted.ratio) {
        mounted.ratio = std::make_shared<double>(ratio);
        element.SizeChanged([kept = mounted.ratio](IInspectable const& sender, xaml::SizeChangedEventArgs const& args) noexcept {
            try {
                KeepRatio(sender.as<xaml::FrameworkElement>(), args.NewSize().Width, *kept);
            } catch (...) {
                // A handler runs inside Apple Music's XAML frame: nothing may escape it.
            }
        });
    }
    const double width = node.Has("width") ? node.Number("width", 0) : element.ActualWidth();
    return width > 0 ? width / ratio : node.Number("height", kAuto);
}

void XamlRenderer::SetGridCells(Mounted& mounted, const RenderNode& node) {
    auto grid = mounted.host ? mounted.host.try_as<controls::Grid>() : nullptr;
    if (!grid) return;
    if (!mounted.gridCells) {
        mounted.gridCells = std::make_shared<GridCells>();
        FollowWidth(grid, mounted.gridCells);
    }
    GridCells& cells = *mounted.gridCells;
    cells.most = uirender::GridColumns(node);
    cells.least = node.Number("minColumn", 0);
    cells.mostRows = static_cast<int>(node.Number("maxRows", 0));
    cells.spans.clear();
    for (const RenderNode& child : node.children) cells.spans.push_back(static_cast<int>(child.Number("span", 1)));
    cells.gap = node.Number("gap", 8);
    if (grid.ColumnSpacing() != cells.gap) grid.ColumnSpacing(cells.gap);
    if (grid.RowSpacing() != cells.gap) grid.RowSpacing(cells.gap);
    LayCells(grid, cells, grid.ActualWidth());
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
