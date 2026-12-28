#include "rule_index.hpp"

#include <algorithm>

namespace ampify::theme {

namespace {

constexpr size_t kLongest = 63;

std::uint64_t LengthBit(const std::string& text) { return std::uint64_t{1} << std::min(text.size(), kLongest); }

}  // namespace

RuleIndex::Key& RuleIndex::Keys::Add(const std::string& text) {
    lengths |= LengthBit(text);
    return byText[text];
}

const RuleIndex::Key* RuleIndex::Keys::Find(const std::string& text) const {
    if (text.empty() || !(lengths & LengthBit(text))) return nullptr;
    auto it = byText.find(text);
    return it == byText.end() ? nullptr : &it->second;
}

RuleIndex::RuleIndex(const std::vector<Assignment>& assignments, const std::function<bool(const Assignment&)>& applies) {
    for (const Assignment& assignment : assignments) {
        const Selector& selector = assignment.selector;
        if (selector.parts.empty() || !applies(assignment)) continue;
        const Compound& last = selector.parts.back();
        std::vector<Rules>& rules = !last.name.empty()   ? m_names.Add(last.name).rules
                                    : !last.type.empty() ? m_types.Add(last.type).rules
                                                         : m_any;
        // The declarations of one rule come one after the other. Several selectors can have one text (`.card`).
        if (!rules.empty() && rules.back().selector->text == selector.text && rules.back().selector->parts == selector.parts) {
            rules.back().assignments.push_back(&assignment);
            continue;
        }
        Rules added{&selector, {}, {&assignment}};
        WantAbove(selector, added.above);
        rules.push_back(std::move(added));
    }
}

int RuleIndex::BitOf(Keys& keys, const std::string& text) {
    Key& key = keys.Add(text);
    if (key.bit == kNoBit) key.bit = m_nextBit++ % static_cast<int>(sizeof(Bits) * 8);
    return key.bit;
}

void RuleIndex::Set(Bits& bits, int bit) { bits[static_cast<size_t>(bit) / 64] |= std::uint64_t{1} << (bit % 64); }

// A part reached through `+` or `~` matches a sibling, which is not above the element; the parts before it match
// elements above that sibling, which are above the element too.
void RuleIndex::WantAbove(const Selector& selector, Bits& above) {
    for (size_t part = selector.parts.size() - 1; part > 0; part--) {
        const Combinator combinator = selector.parts[part].combinator;
        if (combinator == Combinator::Adjacent || combinator == Combinator::Sibling) continue;
        const Compound& wanted = selector.parts[part - 1];
        if (!wanted.type.empty()) Set(above, BitOf(m_types, wanted.type));
        if (!wanted.name.empty()) Set(above, BitOf(m_names, wanted.name));
    }
}

void RuleIndex::Start(size_t elements) {
    m_through.assign(elements, Bits{});
    m_has = {};
}

void RuleIndex::Collect(const std::vector<NodeInfo>& nodes, int position, std::vector<const Assignment*>& found) {
    const NodeInfo& node = nodes[position];
    const Bits above = node.parent >= 0 ? m_through[node.parent] : Bits{};
    auto tryAll = [&](const std::vector<Rules>& group) {
        for (const Rules& rules : group) {
            const Bits& wanted = rules.above;
            if ((wanted[0] & ~above[0]) | (wanted[1] & ~above[1]) | (wanted[2] & ~above[2]) | (wanted[3] & ~above[3])) continue;
            if (!Matches(*rules.selector, nodes, position, &m_has)) continue;
            found.insert(found.end(), rules.assignments.begin(), rules.assignments.end());
        }
    };
    Bits& through = m_through[position];
    through = above;
    auto meet = [&](const Key* key) {
        if (!key) return;
        if (key->bit != kNoBit) Set(through, key->bit);
        tryAll(key->rules);
    };
    meet(m_names.Find(node.name));
    meet(m_types.Find(node.type));
    if (node.fullType != node.type) meet(m_types.Find(node.fullType));
    tryAll(m_any);
}

}  // namespace ampify::theme
