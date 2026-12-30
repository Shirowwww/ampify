#pragma once

// The order the user gives to the entries of Apple Music's sidebar and to the buttons at the right of the playback
// bar (apple.order.sidebar, apple.order.playbar): the entries' keys, joined by '|', with a backslash before a '|' or a
// backslash that is part of a key. Apple's entries have no x:Name in Apple Music 1.1792, so an entry's key is what it
// says (its label), and a button's its name or its type. Pure arithmetic, for src/win/sidebar/user_order.cpp and its
// tests.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ampify {

inline constexpr char kOrderSeparator = '|';
inline constexpr char kOrderEscape = '\\';

// The keys of a setting, in order; empty ones are dropped, so an empty setting is Apple's own order. A backslash
// before anything else is the key's own, as in the settings written before keys were escaped.
inline std::vector<std::string> ParseOrder(std::string_view text) {
    std::vector<std::string> keys;
    std::string key;
    for (std::size_t i = 0; i < text.size(); i++) {
        const char next = i + 1 < text.size() ? text[i + 1] : '\0';
        if (text[i] == kOrderEscape && (next == kOrderSeparator || next == kOrderEscape)) {
            key += next;
            i++;
        } else if (text[i] != kOrderSeparator) {
            key += text[i];
        } else if (!key.empty()) {
            keys.push_back(std::exchange(key, {}));
        }
    }
    if (!key.empty()) keys.push_back(std::move(key));
    return keys;
}

// A key on two lines is left out: settings.txt would refuse the whole order for it.
inline std::string JoinOrder(const std::vector<std::string>& keys) {
    std::string text;
    for (const std::string& key : keys) {
        if (key.empty() || key.find_first_of("\r\n") != std::string::npos) continue;
        if (!text.empty()) text += kOrderSeparator;
        for (char c : key) {
            if (c == kOrderSeparator || c == kOrderEscape) text += kOrderEscape;
            text += c;
        }
    }
    // settings.txt trims its values: a separator, which adds no key, keeps the space at the edge of a name.
    auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    if (!text.empty() && space(text.back())) text += kOrderSeparator;
    if (!text.empty() && space(text.front())) text.insert(text.begin(), kOrderSeparator);
    return text;
}

// The new order of `current` (the indices of its items, in the order they should show): the items `wanted` names
// take the places such items hold now, in the wanted order; the others keep their place. An entry added later (an
// app installed after the order was chosen) so stays where Apple or Ampify puts it, and a named entry that went is
// skipped. Items with the same key (two playlists of one name) keep their order between them: the first takes the first
// place `wanted` gives that key, the second the next one, any more the last.
inline std::vector<std::size_t> UserOrder(const std::vector<std::string>& current,
                                          const std::vector<std::string>& wanted) {
    std::vector<std::size_t> order(current.size());
    std::vector<std::size_t> slots;   // the places of the named items, left to right
    std::vector<std::size_t> named;   // those items, by their rank in `wanted`
    std::vector<std::size_t> ranks;
    std::map<std::string_view, std::size_t> last;  // the rank the last item of a key took
    for (std::size_t index = 0; index < current.size(); index++) {
        order[index] = index;
        const auto seen = last.find(current[index]);
        const std::size_t from = seen == last.end() ? 0 : seen->second + 1;
        const auto found = std::find(wanted.begin() + static_cast<std::ptrdiff_t>(from), wanted.end(), current[index]);
        if (found != wanted.end()) {
            last[current[index]] = static_cast<std::size_t>(found - wanted.begin());
        } else if (seen == last.end()) {
            continue;
        }
        slots.push_back(index);
        named.push_back(index);
        ranks.push_back(last[current[index]]);
    }
    std::vector<std::size_t> byRank(named.size());
    for (std::size_t i = 0; i < byRank.size(); i++) byRank[i] = i;
    std::stable_sort(byRank.begin(), byRank.end(), [&](std::size_t a, std::size_t b) { return ranks[a] < ranks[b]; });
    for (std::size_t i = 0; i < slots.size(); i++) order[slots[i]] = named[byRank[i]];
    return order;
}

}  // namespace ampify
