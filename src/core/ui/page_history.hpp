#pragma once

// The visit to Ampify's pages: the pages the header's arrow and its trail lead back to, oldest first. A page goes with
// its element (uninstalled from the Marketplace, turned off) and may come back with it (a reload), so its step stays
// in the history and is passed over meanwhile. Used by src/win/ui/ui_service_page_host.cpp and its tests.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace ampify {

using PageRoute = std::pair<std::string, std::string>;  // the element, and its page's path

// The steps of `history` whose page is there (`isThere(route)`), oldest first.
template <typename IsThere>
std::vector<std::size_t> ReachableSteps(const std::vector<PageRoute>& history, IsThere isThere) {
    std::vector<std::size_t> steps;
    for (std::size_t i = 0; i < history.size(); i++) {
        if (isThere(history[i])) steps.push_back(i);
    }
    return steps;
}

// Where the trail of the page on screen starts in `history`: after the last jump to a page nothing on the page before
// leads to (`isLink(from, to)`), such as a click in the sidebar. The arrow still goes back over a jump.
template <typename IsLink>
std::size_t TrailStart(const std::vector<PageRoute>& history, const PageRoute& current, IsLink isLink) {
    std::size_t start = history.size();
    while (start > 0) {
        const PageRoute& from = history[start - 1];
        const PageRoute& to = start < history.size() ? history[start] : current;
        if (from.first != to.first && !isLink(from, to)) break;
        start--;
    }
    return start;
}

// The steps the trail names before the page on screen: each element once, for the last of its pages. The pages of one
// element share its title, and the arrow leads back between them.
template <typename IsThere, typename IsLink>
std::vector<std::size_t> TrailSteps(const std::vector<PageRoute>& history, const PageRoute& current, IsThere isThere,
                                    IsLink isLink) {
    std::vector<std::size_t> steps = ReachableSteps(history, isThere);
    std::erase_if(steps, [start = TrailStart(history, current, isLink)](std::size_t step) { return step < start; });
    std::vector<std::size_t> named;
    for (std::size_t i = 0; i < steps.size(); i++) {
        const PageRoute& next = i + 1 < steps.size() ? history[steps[i + 1]] : current;
        if (next.first != history[steps[i]].first) named.push_back(steps[i]);
    }
    return named;
}

}  // namespace ampify
