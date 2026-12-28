// The rows built since the last snapshot, put in their place in it: the result is what a whole snapshot would list.

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "../../src/core/theme/tree_part.hpp"
#include "../test.hpp"

namespace th = ampify::theme;

namespace {

using Random = std::mt19937;

// A live tree: what the walk of Apple Music's would read.
struct Element {
    th::NodeId id = 0;
    std::string name;
    std::vector<Element> children;
};

void Walk(const Element& element, int parent, int depth, int position, int siblings, std::vector<th::NodeInfo>& nodes) {
    th::NodeInfo node;
    node.id = element.id;
    node.name = element.name;
    node.parent = parent;
    node.depth = depth;
    node.position = position;
    node.siblings = siblings;
    const int index = static_cast<int>(nodes.size());
    nodes.push_back(node);
    const int count = static_cast<int>(element.children.size());
    for (int i = 0; i < count; i++) Walk(element.children[i], index, depth + 1, i, count, nodes);
}

std::vector<th::NodeInfo> Snapshot(const Element& root) {
    std::vector<th::NodeInfo> nodes;
    Walk(root, -1, 0, 0, 1, nodes);
    return nodes;
}

class Grower {
public:
    explicit Grower(Random& random) : m_random(random) {}

    Element Grow(int depth) {
        Element element{++m_last, "n" + std::to_string(m_random() % 9), {}};
        const int children = depth > 4 ? 0 : static_cast<int>(m_random() % 4);
        for (int i = 0; i < children; i++) element.children.push_back(Grow(depth + 1));
        return element;
    }

private:
    Random& m_random;
    th::NodeId m_last = 0;
};

// The panels whose rows change: none inside another, as a row that changes is read whole.
void PickPanels(Random& random, Element& element, std::vector<Element*>& panels) {
    if (!element.children.empty() && random() % 3 == 0) {
        panels.push_back(&element);
        return;
    }
    for (Element& child : element.children) PickPanels(random, child, panels);
}

// Scrolls a panel: rows leave, move, are filled again or are built.
th::PanelRows Scroll(Random& random, Grower& grower, Element& panel) {
    std::vector<Element>& rows = panel.children;
    if (random() % 2) rows.erase(rows.begin() + static_cast<long>(random() % rows.size()));
    std::shuffle(rows.begin(), rows.end(), random);
    std::vector<th::NodeId> read;
    for (Element& row : rows) {
        if (random() % 4) continue;
        row.name = "again";
        row.children.push_back(grower.Grow(4));
        read.push_back(row.id);
    }
    for (int added = static_cast<int>(random() % 3); added > 0; added--) {
        Element row = grower.Grow(3);
        read.push_back(row.id);
        rows.insert(rows.begin() + static_cast<long>(random() % (rows.size() + 1)), std::move(row));
    }
    th::PanelRows given{panel.id, {}};
    for (const Element& row : rows) {
        const bool again = std::find(read.begin(), read.end(), row.id) != read.end();
        given.rows.push_back({row.id, again ? Snapshot(row) : std::vector<th::NodeInfo>{}});
    }
    return given;
}

bool Same(const th::NodeInfo& a, const th::NodeInfo& b) {
    return a.id == b.id && a.name == b.name && a.parent == b.parent && a.depth == b.depth && a.position == b.position &&
           a.siblings == b.siblings;
}

}  // namespace

TEST_CASE(TreePart_ListsWhatAWholeSnapshotWould) {
    Random random(20261227);
    size_t fresh = 0, kept = 0;
    for (int round = 0; round < 300; round++) {
        Grower grower(random);
        Element root = grower.Grow(0);
        th::TreePart part{Snapshot(root), {}};
        std::vector<Element*> panels;
        PickPanels(random, root, panels);
        std::vector<th::PanelRows> given;
        std::vector<th::NodeId> read;
        for (Element* panel : panels) {
            given.push_back(Scroll(random, grower, *panel));
            for (const auto& row : given.back().rows) {
                for (const th::NodeInfo& node : row.nodes) read.push_back(node.id);
            }
        }
        th::ReplaceRows(part, std::move(given));

        const std::vector<th::NodeInfo> expected = Snapshot(root);
        CHECK(part.nodes.size() == expected.size());
        CHECK(part.fresh.size() == expected.size());
        CHECK(std::equal(part.nodes.begin(), part.nodes.end(), expected.begin(), expected.end(), Same));
        for (size_t i = 0; i < part.nodes.size(); i++) {
            const bool again = std::find(read.begin(), read.end(), part.nodes[i].id) != read.end();
            CHECK((part.fresh[i] != 0) == again);
            (again ? fresh : kept)++;
        }
    }
    CHECK(fresh > 1000);
    CHECK(kept > 1000);
}

TEST_CASE(TreePart_LeavesOutARowThePanelNeverHeldAndAnUnknownPanel) {
    Element root{1, "page", {{2, "list", {{3, "row", {}}}}, {4, "after", {}}}};
    th::TreePart part{Snapshot(root), {}};
    th::ReplaceRows(part, {{2, {{3, {}}, {77, {}}}}, {99, {{5, Snapshot({5, "lost", {}})}}}});
    CHECK(part.nodes.size() == size_t{4});
    CHECK(part.nodes[2].siblings == 1);
    CHECK(part.nodes[3].id == th::NodeId{4});
    CHECK(std::none_of(part.fresh.begin(), part.fresh.end(), [](char fresh) { return fresh != 0; }));
}
