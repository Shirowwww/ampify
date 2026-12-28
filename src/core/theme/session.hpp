#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../base/journal.hpp"
#include "engine.hpp"
#include "inspector.hpp"
#include "theme.hpp"
#include "tree.hpp"

namespace ampify::theme {

// What the interface thread should have on screen, as the worker thread decides it (see worker.hpp).
struct SessionRequest {
    std::string themeId;                 // folder of the wanted theme, empty for none
    std::shared_ptr<const Theme> theme;  // the loaded theme, null when themeId is empty
    std::string schemeReason;            // why this scheme ("Windows dark mode", "schedule 19:00"), may be empty
    std::vector<std::shared_ptr<const Theme>> snippets;  // the enabled snippets, loaded with LoadSnippet, in id order
    std::shared_ptr<const Theme> layout;  // the rules of sidebar.json and home.json, null when neither file exists
    GlassLevel glass = GlassLevel::Full;  // the level every source was loaded with, for what Ampify draws itself
    std::uint64_t generation = 0;        // changes each time the worker loads again (settings, files, snippets, time)
    bool inspect = false;                // ask for an inspector dump on this tick
    bool artworkOnly = false;            // this generation differs from the last by the artwork's colours alone
};

// Keeps the tree in line with the request. Runs on the interface thread, once per tick.
class ThemeSession {
public:
    explicit ThemeSession(Journal& journal);

    // A new generation applies the new set: the theme, then the snippets over it, then the layout. For the same theme
    // (saved again, another scheme, a snippet switched on or off) it goes over what is applied: the engine writes what
    // changed and gives back what is no longer set, so switching a snippet off brings back what was under it. Another
    // theme, or a change of order, restores everything first.
    // The same generation applies again, which styles the elements that appeared since the last tick and writes
    // nothing else. Empty themeId with no snippet and no layout restores. The problems of each source go to the
    // log once per generation, with the name of the source. Returns the inspector's walk of the tree when the request
    // asks for one and the tree has elements (an empty tree waits for a later tick).
    std::optional<Inspection> Tick(TreeBackend& tree, const SessionRequest& request);

    // Applies the current set again, without reloading anything: for new elements (a page, rows realised while
    // scrolling) between two ticks. Does nothing before the first tick or when nothing is applied.
    void Reapply(TreeBackend& tree);

    // The same for the rows built since the last snapshot alone (TreeBackend::SnapshotRows). False when it takes Reapply.
    bool ReapplyRows(TreeBackend& tree);

    bool Active() const { return m_engine.Active(); }
    // How many values the last Tick or Reapply wrote (0 when nothing is applied).
    int LastApplied() const { return m_lastApplied; }
    // The first of them, as "element property" (ThemeEngine::LastWritten).
    const std::vector<std::string>& LastWritten() const { return m_engine.LastWritten(); }
    const std::map<std::pair<NodeId, std::string>, Value>& Originals() const { return m_engine.Originals(); }
    const std::map<std::string, ThemeEngine::Refusal>& Refusals() const { return m_engine.Refusals(); }
    void RecordRefusedElements(bool on) { m_engine.RecordRefusedElements(on); }

    // What the session applies, theme and snippets together; null when nothing is applied. For Ampify.fonts and the like.
    std::shared_ptr<const Theme> Applied() const { return m_composed; }

private:
    void JournalSources(const SessionRequest& request, bool themeWanted);

    Journal& m_journal;
    ThemeEngine m_engine;
    std::uint64_t m_generation = 0;
    bool m_hasGeneration = false;
    std::string m_themeId;
    std::shared_ptr<const Theme> m_composed;
    int m_lastApplied = 0;
};

}  // namespace ampify::theme
