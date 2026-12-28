#pragma once

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../base/journal.hpp"
#include "theme.hpp"
#include "tree.hpp"

namespace ampify::theme {

// Applies a theme to the live tree and takes it back off.
//
// Every value the engine changes is first read and stored as its original value. Restore writes those
// originals back, so removing a theme (or choosing "none") returns the interface to what it was, without a restart.
// Applying is idempotent: a value that is already in place is not written again, so the engine can run on a timer
// to style elements that appear later (a page opened for the first time).
//
// The position of an element among its siblings (kOrderProperty) is not a value like the others: moving one element
// shifts the others. Moves are made in the order of their target position, which places every element in one pass,
// and Restore undoes them in the reverse order.
//
// The :hover rules make a cascade of their own. Their winners go to the backend (TreeBackend::SetHover), which shows
// them while the pointer is over the element, or over the element a value watches (`Grid#Row:hover Button`: the row
// that holds the button, found again on every pass); the engine remembers what it gave, so it calls the backend only when
// that changes, and takes every hover off in Restore (the backend then stops following the pointer).
//
// The ::before and ::after rules make a decorative image per panel (TreeBackend::SetDecor). The engine asks for it on
// every pass, so the backend can put it back if the app emptied the panel, and takes it off when the rule goes or the
// theme comes off.
//
// Must run on the interface thread, like the backend it drives.
class ThemeEngine {
public:
    struct Report {
        int applied = 0;    // values written in this pass
        int unchanged = 0;  // values that were already in place
        int refused = 0;    // the backend refused the element, the property, or the value
    };

    explicit ThemeEngine(Journal& journal);

    Report Apply(const Theme& theme, TreeBackend& tree);

    // Applies the theme to the rows of `part` alone, and to what holds them. Nothing when it takes a whole pass: the
    // theme is not on yet, or a rule moves an element of these rows. What the rest of the window owes to new rows
    // (`:has`, `:last-child`) waits for that pass, which must come once the rows have settled.
    std::optional<Report> ApplyRows(const Theme& theme, TreeBackend& tree, const TreePart& part);

    // Puts back every original value and forgets them. Elements that no longer exist are skipped.
    // With `keepMoves`, the moved items stay where they are and a later Restore still undoes them: for a next set that
    // places the same items the same way.
    void Restore(TreeBackend& tree, bool keepMoves = false);

    // Before a new version of the same set goes over the current one (a theme saved again, another scheme): the next
    // pass is reported in the log like a first one, and refusals are reported again.
    void Rearm() {
        m_passes = 0;
        m_reported.clear();
        m_refusals.clear();
        m_refusedResources.clear();
    }

    // The resources the app refused are written again at the next pass, without reporting them again.
    void RetryRefusedResources() { m_refusedResources.clear(); }

    // What the engine refused since the theme went on (or since Rearm), by the key the log names it once under: its
    // message and, once RecordRefusedElements is on, every element it was refused on (none for a resource or the
    // dictionary). The log line stays single, so a timer does not repeat it; the offline bench counts the elements.
    struct Refusal {
        std::string message;
        std::set<NodeId> elements;
    };
    const std::map<std::string, Refusal>& Refusals() const { return m_refusals; }
    // Off in the app: a virtualised list would grow the set for the whole session. The offline bench turns it on.
    void RecordRefusedElements(bool on) { m_recordRefusedElements = on; }

    bool Active() const { return m_active; }
    // The value each changed element and property gets back at Restore, for the inspector (inspector.json).
    const std::map<std::pair<NodeId, std::string>, Value>& Originals() const { return m_originals; }
    size_t OriginalCount() const {
        return m_originals.size() + m_resourceOriginals.size() + m_moves.size() + m_reparents.size() + m_hovers.size() +
               m_decors.size();
    }
    // The first values the last pass wrote, as "element property", for the log of a pass that should write none.
    const std::vector<std::string>& LastWritten() const { return m_written; }

private:
    // Every element the engine holds a value, a place, a state or an image of, in order.
    std::vector<NodeId> Remembered() const;
    // Drops all that is held under the id of an element that took it from another one.
    void ForgetElement(NodeId id, TreeBackend& tree);
    // Which elements a pass over new rows goes over: those rows, and every parent of theirs, whose values they inherit.
    enum class Visit : char { No, Above, Row };
    // Goes over the elements `visited` says, all of them when null. An
    // element that is `known` (the engine remembers something of it) is visited without a rule too. False when a rule
    // moves one of the elements of a part, which takes the whole tree.
    bool ApplyAssignments(const Theme& theme, TreeBackend& tree, const std::vector<NodeInfo>& nodes,
                          const std::vector<char>& known, const std::vector<Visit>* visited, Report& report);
    // The winning declaration of each property of one element.
    using Winners = std::map<std::string, const Assignment*>;
    // The text properties (colour, font) a panel cannot hold pass down to the texts inside it, as CSS inherits them.
    // Returns what the element passes on: `fromAbove` itself, or a set of its own added to `passedOn`. `winners` loses
    // what goes down, and a text gains what came from above when it has no rule of its own for it.
    static const Winners* InheritTextValues(const NodeInfo& node, Winners& winners, const Winners* fromAbove,
                                            std::deque<Winners>& passedOn, TreeBackend& tree);
    void ApplyResources(const Theme& theme, TreeBackend& tree, Report& report);
    void ApplyDictionary(const Theme& theme, TreeBackend& tree, Report& report);
    void Refuse(const std::string& key, const std::string& message, Report& report, NodeId node = 0);

    struct Move {
        NodeId id = 0;
        Value before;  // the position before this move
    };
    struct PendingMove {
        const NodeInfo* node = nullptr;
        const Assignment* assignment = nullptr;
    };
    void ApplyMoves(std::vector<PendingMove>& pending, TreeBackend& tree, Report& report);
    // An element moved into another container (move-to): where it was, for Restore.
    struct Reparent {
        NodeId id = 0;
        NodeId parent = 0;  // the parent it had before the theme
        int index = -1;     // its place among that parent's children
    };
    void ApplyReparents(const std::vector<PendingMove>& pending, const std::vector<NodeInfo>& nodes, TreeBackend& tree,
                        Report& report);
    void GiveBackReparents(const std::vector<PendingMove>& pending, const std::vector<NodeInfo>& nodes,
                           TreeBackend& tree, Report& report);
    // A SplitView's pane keeps its template's placement (pane.hpp): `fitted` holds the width written instead of auto.
    void PlacePane(const std::vector<NodeInfo>& nodes, int position, std::map<std::string, const Assignment*>& winners,
                   std::optional<Assignment>& fitted, TreeBackend& tree, Report& report);
    // window-inset-left and -right become the element's Margin, from where its parent is laid out: `reached` holds
    // that margin. The element goes to `watched`, laid out or not, so the backend places it again at each new size.
    static void ReachWindow(const std::vector<NodeInfo>& nodes, int position, Winners& winners,
                            std::optional<Assignment>& reached, const std::optional<ViewSize>& size, TreeBackend& tree,
                            std::vector<Placement>& watched);
    bool WriteValue(const NodeInfo& node, const Assignment& assignment, TreeBackend& tree, Report& report, bool keep);
    std::optional<Value> Resolve(NodeId id, const std::string& property, const Value& value, const Value& current,
                                 TreeBackend& tree);
    // The winning declaration of each state, property and watched element of an element (:hover, :focus, :active).
    // The watched element is an index in the snapshot, -1 for the element itself (HoverValue::watch).
    using StateWinners = std::map<std::tuple<Trigger, std::string, int>, const Assignment*>;
    void ApplyHover(const NodeInfo& node, const StateWinners& winners, const std::vector<NodeInfo>& nodes,
                    TreeBackend& tree, Report& report);
    std::vector<HoverValue> StateValues(const NodeInfo& node, const StateWinners& winners,
                                        const std::vector<NodeInfo>& nodes, TreeBackend& tree, Report& report);
    void GiveBack(const NodeInfo& node, const std::map<std::string, const Assignment*>& winners, TreeBackend& tree,
                  Report& report);
    // The winning declaration of each ::before and ::after property of an element: among every source, and among the
    // theme's own (ThemeKeepsDecor).
    using DecorWinners = std::map<std::pair<PseudoElement, std::string>, const Assignment*>;
    void ApplyDecors(const NodeInfo& node, const DecorWinners& winners, const DecorWinners& themeWinners,
                     TreeBackend& tree, Report& report);
    void PlaceDecor(const NodeInfo& node, PseudoElement slot, const Decor& decor, const Assignment& content,
                    TreeBackend& tree, Report& report);
    void ForgetDecors(const std::function<bool(NodeId)>& kept, TreeBackend& tree);

    Journal& m_journal;
    std::map<std::pair<NodeId, std::string>, Value> m_originals;  // element and XAML property, first value seen
    std::map<std::pair<NodeId, std::string>, Value> m_baseSizes;  // the same, for a relative font size: the size seen
                                                                   // before the theme, which the next passes no longer read
    std::map<std::string, Value> m_resourceOriginals;             // resource key, first value seen
    std::map<std::string, Value> m_refusedResources;  // resource key, the value the app refused: not tried each pass
    std::vector<Move> m_moves;  // every change of position, in the order made
    std::vector<Reparent> m_reparents;  // every element moved into another container, in the order moved
    std::map<NodeId, std::vector<HoverValue>> m_hovers;  // the state values the backend holds for each element
    std::map<std::pair<NodeId, PseudoElement>, Decor> m_decors;  // the ::before and ::after images in each panel
    std::string m_dictionary;  // the resource dictionary currently merged, empty when none
    std::string m_refusedDictionary;  // the one the app could not read: not tried each pass
    std::set<std::string> m_reported;  // refusals already written to the log, so a timer does not repeat them
    std::map<std::string, Refusal> m_refusals;
    bool m_recordRefusedElements = false;
    bool m_active = false;
    // Passes since the theme was applied. The first one writes each value to the log; the later ones (page changes,
    // rows realised while scrolling) only a summary, for the first few, so the log stays readable.
    int m_passes = 0;
    bool m_detailed = true;
    std::vector<std::string> m_written;  // LastWritten
};

}  // namespace ampify::theme
