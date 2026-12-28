#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "selector.hpp"
#include "theme.hpp"
#include "tree.hpp"

namespace ampify::theme {

// The rules a pass has to try on each element of a snapshot. A theme has some 600 of them and Apple Music's Browse page
// 7000 elements: trying each rule of an element's type, and walking up its parents for each, took 45 ms on the
// interface thread, at every pass while a page scrolls.
//
// The rules are grouped by the last part of their selector (the element that receives them), and each selector keeps
// the types and names its earlier parts want above that element, as bits. An element whose parents do not have them all
// is refused by comparing bits, as browsers do; Matches decides for the others, so the answer is always its own.
class RuleIndex {
public:
    // `applies` leaves out the assignments that no element takes in this pass (an @media that does not hold).
    RuleIndex(const std::vector<Assignment>& assignments, const std::function<bool(const Assignment&)>& applies);

    // Before the elements of a snapshot, which Collect then takes in their order.
    void Start(size_t elements);

    // Writes to `found` every assignment whose selector matches the element at `position`. Its parent must have been
    // through Collect before it.
    void Collect(const std::vector<NodeInfo>& nodes, int position, std::vector<const Assignment*>& found);

private:
    // One bit per type or #name that a selector wants above its element. Two of them may share one: a bit that is
    // set proves nothing, one that is missing does.
    using Bits = std::array<std::uint64_t, 4>;
    static constexpr int kNoBit = -1;

    // The assignments that share one selector.
    struct Rules {
        const Selector* selector = nullptr;
        Bits above{};
        std::vector<const Assignment*> assignments;
    };
    struct Key {
        int bit = kNoBit;
        std::vector<Rules> rules;  // those whose last part is this type or #name
    };
    struct Hash {
        using is_transparent = void;
        size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
    };
    // The keys of one kind (types, or names), found by an element's own text.
    struct Keys {
        std::unordered_map<std::string, Key, Hash, std::equal_to<>> byText;
        std::uint64_t lengths = 0;  // the lengths of the texts (63 for longer ones): most elements stop here

        Key& Add(const std::string& text);
        const Key* Find(const std::string& text) const;
    };

    void WantAbove(const Selector& selector, Bits& above);
    int BitOf(Keys& keys, const std::string& text);
    static void Set(Bits& bits, int bit);

    Keys m_types;
    Keys m_names;
    std::vector<Rules> m_any;  // a last part with neither type nor #name
    int m_nextBit = 0;
    HasAnswers m_has;
    std::vector<Bits> m_through;  // per element: the bits of it and of every parent above it
};

}  // namespace ampify::theme
