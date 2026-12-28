#pragma once

#include <vector>

#include "tree.hpp"

namespace ampify::theme {

// The children a panel has now.
struct PanelRows {
    NodeId panel = 0;
    struct Row {
        NodeId id = 0;
        // The row and what it holds, as a snapshot of their own (the row first, its parent -1, its depth 0). Empty for a
        // row that did not change: what the last snapshot says of it stays.
        std::vector<NodeInfo> nodes;
    };
    std::vector<Row> rows;  // in the panel's order
};

// Puts the rows of each panel in place in `part.nodes`, and marks in `part.fresh` those that were read again. A row said
// unchanged that the panel did not hold is left out. A panel that is not in the tree changes nothing.
void ReplaceRows(TreePart& part, std::vector<PanelRows> panels);

}  // namespace ampify::theme
