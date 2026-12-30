#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include "look.hpp"

namespace ampify::theme {

// What was chosen in the Look tab and still has to be written, and what Undo gives back. It outlives the page, which is
// built again when the window turns light or dark: a choice made just before is written all the same.
class LookChanges {
public:
    static constexpr std::size_t kMostUndo = 30;

    // `now`: the settings with what waits.
    void Choose(const Settings& now, const SettingsChange& change) {
        for (const auto& [key, value] : Reverse(now, change)) m_onDisk.try_emplace(key, value);
        KeepWritten();
        m_undo.push_back(Reverse(now, change));
        if (m_undo.size() > kMostUndo) m_undo.erase(m_undo.begin());
        Add(change);
    }

    bool CanUndo() const { return !m_undo.empty(); }

    void Undo() {
        if (m_undo.empty()) return;
        KeepWritten();
        const SettingsChange back = std::move(m_undo.back());
        m_undo.pop_back();
        Add(back);
    }

    const SettingsChange& Waiting() const { return m_waiting; }

    // What waits, to be written now, and what settings.txt took of it.
    SettingsChange Take() { return std::exchange(m_waiting, {}); }
    void Wrote(const SettingsChange& change) {
        for (const auto& [key, value] : change) m_onDisk[key] = value;
    }

    // Forgets everything when one of these settings was changed elsewhere since (Marketplace, ampify): what waits and
    // what Undo gives back would go over it. `disk`: the settings as they are written.
    void Follow(const Settings& disk) {
        if (Changes(disk, m_onDisk)) *this = {};
    }

    // What was taken could not be written: Undo is what it was before those choices.
    void Failed() { m_undo = m_written; }

private:
    void KeepWritten() {
        if (m_waiting.empty()) m_written = m_undo;
    }
    void Add(const SettingsChange& change) {
        for (const auto& [key, value] : change) m_waiting[key] = value;
    }

    SettingsChange m_waiting;
    SettingsChange m_onDisk;  // the settings touched, as last known in settings.txt
    std::vector<SettingsChange> m_undo;
    std::vector<SettingsChange> m_written;  // m_undo when nothing was waiting
};

}  // namespace ampify::theme
