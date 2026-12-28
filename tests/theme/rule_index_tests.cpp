// The rule index only skips work: on any tree, it must find what trying every rule on every element finds.

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "../../src/core/theme/rule_index.hpp"
#include "../../src/core/theme/selector.hpp"
#include "../test.hpp"

namespace th = ampify::theme;

namespace {

using Random = std::mt19937;

const std::string& OneOf(Random& random, const std::vector<std::string>& choices) {
    return choices[random() % choices.size()];
}

const std::vector<std::string> kTypes{"Grid", "Border", "TextBlock", "Button", "AMP.Card"};
const std::vector<std::string> kNames{"", "", "Root", "Bar", "Title"};

// A tree in the order of a snapshot: each element after its parent, its whole subtree before its next sibling.
void Grow(Random& random, std::vector<th::NodeInfo>& nodes, int parent, int depth) {
    const int children = depth > 5 ? 0 : static_cast<int>(random() % 4);
    for (int i = 0; i < children; i++) {
        th::NodeInfo node;
        node.id = nodes.size() + 1;
        node.fullType = OneOf(random, kTypes);
        node.type = node.fullType.substr(node.fullType.rfind('.') + 1);
        if (random() % 2) node.fullType = "Microsoft.UI.Xaml.Controls." + node.type;
        node.name = OneOf(random, kNames);
        node.parent = parent;
        node.depth = depth;
        node.position = i;
        node.siblings = children;
        node.selected = random() % 5 == 0;
        nodes.push_back(node);
        Grow(random, nodes, static_cast<int>(nodes.size()) - 1, depth + 1);
    }
}

std::string Part(Random& random) {
    std::string part = random() % 4 ? OneOf(random, kTypes) : std::string();
    const std::string& name = OneOf(random, kNames);
    if (!name.empty()) part += "#" + name;
    if (part.empty()) part = "*";
    switch (random() % 8) {
        case 0: return part + ":first-child";
        case 1: return part + ":not(#Bar)";
        case 2: return part + (random() % 2 ? ":has(> TextBlock)" : ":has(#Bar Button)");
        case 3: return part + ":selected";
        default: return part;
    }
}

std::vector<th::Assignment> Rules(Random& random, int count) {
    static const std::vector<std::string> joints{" ", " ", " > ", " + ", " ~ "};
    std::vector<th::Assignment> rules;
    while (static_cast<int>(rules.size()) < count) {
        std::string text = Part(random);
        for (int more = static_cast<int>(random() % 4); more > 0; more--) text += OneOf(random, joints) + Part(random);
        std::optional<th::Selector> selector = th::ParseSelector(text);
        if (!selector) continue;
        for (int declarations = 1 + static_cast<int>(random() % 2); declarations > 0; declarations--) {
            th::Assignment rule;
            rule.selector = *selector;
            rule.order = static_cast<int>(rules.size());
            rules.push_back(std::move(rule));
        }
    }
    return rules;
}

std::vector<int> Orders(const std::vector<const th::Assignment*>& found) {
    std::vector<int> orders;
    for (const th::Assignment* assignment : found) orders.push_back(assignment->order);
    std::sort(orders.begin(), orders.end());
    return orders;
}

}  // namespace

TEST_CASE(RuleIndex_FindsWhatTryingEveryRuleFinds) {
    Random random(20261227);
    size_t matches = 0;
    for (int round = 0; round < 60; round++) {
        std::vector<th::NodeInfo> nodes(1);
        nodes[0].type = nodes[0].fullType = "Grid";
        Grow(random, nodes, 0, 1);
        const std::vector<th::Assignment> rules = Rules(random, 80);
        auto applies = [](const th::Assignment& assignment) { return assignment.order % 7 != 0; };

        th::RuleIndex index(rules, applies);
        index.Start(nodes.size());
        for (int position = 0; position < static_cast<int>(nodes.size()); position++) {
            std::vector<const th::Assignment*> found, expected;
            index.Collect(nodes, position, found);
            for (const th::Assignment& rule : rules) {
                if (applies(rule) && th::Matches(rule.selector, nodes, position)) expected.push_back(&rule);
            }
            CHECK(Orders(found) == Orders(expected));
            matches += expected.size();
        }
    }
    CHECK(matches > 1000);  // the rules do reach these trees
}
