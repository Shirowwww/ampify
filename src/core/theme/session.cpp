#include "session.hpp"

#include <utility>

#include "snippets.hpp"

namespace ampify::theme {

namespace {

// The rules that move elements among their siblings, as selector and position.
std::vector<std::pair<std::string, std::string>> OrderRules(const Theme& theme) {
    std::vector<std::pair<std::string, std::string>> rules;
    for (const Assignment& assignment : theme.assignments) {
        if (assignment.property == kOrderProperty) {
            // A `revert` stays in the list as its own entry: it can undo a move, so adding or dropping one is a change.
            rules.emplace_back(assignment.selector.text, assignment.revert ? std::string("revert") : assignment.value.text);
        }
    }
    return rules;
}

}  // namespace

ThemeSession::ThemeSession(Journal& journal) : m_journal(journal), m_engine(journal) {}

void ThemeSession::JournalSources(const SessionRequest& request, bool themeWanted) {
    if (themeWanted) {
        std::string text = "Theme \"" + request.theme->name + "\" loaded";
        if (!request.theme->scheme.empty()) {
            text += ", scheme " + request.theme->scheme;
            if (!request.schemeReason.empty()) text += " (" + request.schemeReason + ")";
        }
        m_journal.Write(text);
    } else if (!request.themeId.empty()) {
        m_journal.Write("Theme \"" + request.themeId + "\" refused, nothing is applied");
    }
    if (request.theme && !request.themeId.empty()) {
        for (const std::string& problem : request.theme->problems) {
            m_journal.Write("Theme \"" + request.themeId + "\": " + problem);
        }
    }

    for (const std::shared_ptr<const Theme>& snippet : request.snippets) {
        if (!snippet) continue;
        m_journal.Write("Snippet \"" + snippet->id + "\" " +
                        (snippet->usable ? std::string("loaded") : std::string("refused, nothing is applied")));
        for (const std::string& problem : snippet->problems) {
            m_journal.Write("Snippet \"" + snippet->id + "\": " + problem);
        }
    }

    if (request.layout) {
        for (const std::string& problem : request.layout->problems) m_journal.Write("Layout: " + problem);
    }
}

void ThemeSession::Reapply(TreeBackend& tree) {
    m_lastApplied = m_composed ? m_engine.Apply(*m_composed, tree).applied : 0;
}

bool ThemeSession::ReapplyRows(TreeBackend& tree) {
    if (!m_composed) return true;
    const TreePart* part = tree.SnapshotRows();
    const std::optional<ThemeEngine::Report> report = part ? m_engine.ApplyRows(*m_composed, tree, *part) : std::nullopt;
    if (!report) return false;
    m_lastApplied = report->applied;
    return true;
}

std::optional<Inspection> ThemeSession::Tick(TreeBackend& tree, const SessionRequest& request) {
    if (!m_hasGeneration || request.generation != m_generation || request.themeId != m_themeId) {
        bool sameTheme = m_hasGeneration && request.themeId == m_themeId;
        // A new song's colours load the set again: the log and the refusals stay as they were, or every song wrote
        // the sources, the refusals and the values again. Only the very next generation: one missed while the window
        // was hidden may hold a real change.
        const bool quiet = sameTheme && request.artworkOnly && request.generation == m_generation + 1;
        std::shared_ptr<const Theme> previous = m_composed;
        m_generation = request.generation;
        m_hasGeneration = true;
        m_themeId = request.themeId;

        bool themeWanted = !request.themeId.empty() && request.theme && request.theme->usable;
        if (!quiet) JournalSources(request, themeWanted);

        bool anything = themeWanted || (request.layout && !request.layout->assignments.empty());
        for (const std::shared_ptr<const Theme>& snippet : request.snippets) {
            anything = anything || (snippet && snippet->usable);
        }

        m_composed.reset();
        if (anything) {
            m_composed = std::make_shared<const Theme>(
                ComposeTheme(themeWanted ? request.theme.get() : nullptr, request.snippets, request.layout.get()));
        }

        // The same theme saved again, or another of its schemes, goes over what is on screen: the engine writes what
        // changed and gives back what is no longer set, so a save shows at once instead of undoing and redoing every
        // value. Another theme, or a change of order (only a restore undoes a move), starts from Apple Music's values.
        // Another theme with the same order (sidebar.json's) leaves the items in place: moving them away and back
        // emptied the sidebar's groups.
        const bool sameOrder = previous && m_composed && OrderRules(*previous) == OrderRules(*m_composed);
        const bool over = sameTheme && sameOrder;
        if (over) {
            if (quiet) {
                m_engine.RetryRefusedResources();  // once a song, should a refusal have been passing
            } else {
                m_engine.Rearm();
            }
        } else if (m_engine.Active()) {
            m_engine.Restore(tree, sameOrder);
        }
    }

    m_lastApplied = m_composed ? m_engine.Apply(*m_composed, tree).applied : 0;

    // An empty tree is the window before its content (first-run licence, start-up): no dump yet, the request stays and
    // the next tick tries again (seen on the bench: "Tree (0 elements)" written two seconds after start).
    if (request.inspect && !tree.Snapshot().empty()) return Inspect(tree);
    return std::nullopt;
}

}  // namespace ampify::theme
