#include "tree_part.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace ampify::theme {

namespace {

class Rebuild {
public:
    Rebuild(TreePart& part, std::vector<PanelRows>& panels) : m_old(std::move(part.nodes)), m_out(part) {
        for (PanelRows& panel : panels) m_panels.emplace(panel.panel, &panel);
        m_out.nodes = {};
        m_out.nodes.reserve(m_old.size());
        m_out.fresh.clear();
    }

    void Run() {
        for (size_t root = 0; root < m_old.size(); root = End(root)) Take(root, -1);
        m_out.fresh.resize(m_out.nodes.size(), 0);
    }

private:
    // Past the last element inside `index`: they are listed right after it, each with a parent at or after it.
    size_t End(size_t index) const {
        size_t end = index + 1;
        while (end < m_old.size() && m_old[end].parent >= static_cast<int>(index)) end++;
        return end;
    }

    // Moves an element of the last snapshot and what it holds to the new one. The elements before a panel only change
    // their parent's index.
    void Take(size_t index, int parent) {
        const int at = static_cast<int>(m_out.nodes.size());
        auto listed = m_panels.find(m_old[index].id);
        PanelRows* panel = listed == m_panels.end() ? nullptr : listed->second;
        if (panel) m_panels.erase(listed);  // once: an id is an address, and the walk may meet it twice
        const size_t end = End(index);
        m_out.nodes.push_back(std::move(m_old[index]));
        m_out.nodes.back().parent = parent;
        if (panel) {
            TakeRows(*panel, index, end, at);
            return;
        }
        for (size_t child = index + 1; child < end; child = End(child)) Take(child, at);
    }

    void TakeRows(PanelRows& panel, size_t index, size_t end, int at) {
        std::unordered_map<NodeId, size_t> before;
        for (size_t child = index + 1; child < end; child = End(child)) before.emplace(m_old[child].id, child);
        std::erase_if(panel.rows, [&](const PanelRows::Row& row) { return row.nodes.empty() && !before.count(row.id); });
        const int depth = m_out.nodes[at].depth + 1;
        const bool player = m_out.nodes[at].player;
        const int siblings = static_cast<int>(panel.rows.size());
        for (int position = 0; position < siblings; position++) {
            PanelRows::Row& row = panel.rows[position];
            const int first = static_cast<int>(m_out.nodes.size());
            if (row.nodes.empty()) {
                Take(before[row.id], at);
            } else {
                m_out.fresh.resize(m_out.nodes.size(), 0);
                for (NodeInfo& node : row.nodes) {
                    node.parent = node.parent < 0 ? at : node.parent + first;
                    node.depth += depth;
                    node.player = player;
                    m_out.nodes.push_back(std::move(node));
                }
                m_out.fresh.resize(m_out.nodes.size(), 1);
            }
            m_out.nodes[first].position = position;
            m_out.nodes[first].siblings = siblings;
        }
    }

    std::vector<NodeInfo> m_old;
    TreePart& m_out;
    std::unordered_map<NodeId, PanelRows*> m_panels;
};

}  // namespace

void ReplaceRows(TreePart& part, std::vector<PanelRows> panels) { Rebuild(part, panels).Run(); }

}  // namespace ampify::theme
