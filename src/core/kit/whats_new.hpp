#pragma once

// The panels Ampify opens by itself. After a fresh install, once: the choice of a look. After an update, once: what is new
// for the person since the release they ran before: the panel of the changes since then shown once after
// an update, and the "New" marks on the Ampify page's settings and on the Marketplace's elements. The bookkeeping lives
// in state.txt; the kernel, the settings page and the command line share these rules.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../base/json.hpp"
#include "../base/settings.hpp"

namespace ampify {

class UiModel;

// state.txt keys. elements_updated_for is the release that last updated the elements: kept by the releases before
// ampify_version was, it tells an update from one of them from a fresh install.
inline constexpr char kRanVersionKey[] = "ampify_version";      // the release that started last
inline constexpr char kPreviousVersionKey[] = "previous_version";  // the one before it; empty after a fresh install
inline constexpr char kNotesShownKey[] = "whats_new_shown";     // the release whose panel was shown
inline constexpr char kSettingsSeenKey[] = "new_settings_seen";  // new settings opened or changed, keys joined by ','
inline constexpr char kElementsUpdatedKey[] = "elements_updated_for";
inline constexpr char kMarketKnownKey[] = "market_known";  // the catalog ids listed at the last reading
inline constexpr char kMarketNewKey[] = "market_new";      // the ids that came since and were not opened yet

// At a start of `current`: when another release (or none) started last, records it as the previous one and forgets
// the settings seen. True when `state` changed and must be saved.
bool NoteReleaseStart(Settings& state, std::string_view current);

// True when the panel of the changes is due: an update from an older release, not yet shown.
bool ReleaseNotesDue(const Settings& state, std::string_view current);
void MarkReleaseNotesShown(Settings& state, std::string_view current);

// True when something that came in `since` is new to a person who ran `previous` before `current`. Never after a
// fresh install (empty previous) nor for an empty since.
bool IsNewSince(std::string_view since, std::string_view previous, std::string_view current);

// Whether the settings page marks the setting `key` as new (its row's since, the previous release, not seen yet), and
// the record that it was opened or changed.
bool IsNewSetting(const Settings& state, std::string_view key, std::string_view current);
void MarkSettingSeen(Settings& state, std::string_view key);

// The part of `changelog` (sections `## X.Y.Z (date)`, the newest first) to show to a person who ran `previous` before: the
// first section, and those of the releases they skipped.
std::string_view NotesSince(std::string_view changelog, std::string_view previous);

// One block of a changelog: a release (## heading), a ### heading, a paragraph or a list item, its inline marks taken
// out. A text about a single release has no Release block: the panel's title says which one it is.
struct NoteBlock {
    enum class Kind { Release, Heading, Paragraph, Bullet };
    Kind kind = Kind::Paragraph;
    std::string text;
    // The same in two parts, for a page that sets one off: a release's version and its date ("2026-12-30"), or what a list
    // item says first and its details, without issue numbers, `code` still between its marks.
    std::string lead{}, rest{};
};
std::vector<NoteBlock> ParseReleaseNotes(std::string_view markdown);

// The blocks as an interface tree (ui_model.hpp) for the panel: headings in bold, list items after a bullet, as many as
// a tree may hold.
Json ReleaseNotesTree(std::span<const NoteBlock> blocks);

// Opens the panel of the changes up to `version` as a popup of the interface, under an owner no element can be (the ':' is
// not allowed in an element id). False, and nothing opened, for empty notes.
inline constexpr char kReleaseNotesOwner[] = "ampify:whats-new";
bool OpenReleaseNotes(UiModel& model, std::string_view version, std::string_view notes);

// True when the choice of a first look is due: a fresh install, not asked yet, where nothing was chosen meanwhile
// (`ampify theme set`, settings kept from an earlier install).
inline constexpr char kWelcomeShownKey[] = "welcome_shown";
bool WelcomeDue(const Settings& state, const Settings& settings);
// Opens it, under an owner of its own (ui_service_welcome.cpp draws it).
inline constexpr char kWelcomeOwner[] = "ampify:welcome";
void OpenWelcome(UiModel& model);

// An event of the interface for the owner of one of these panels, which no extension takes: true when it is one. Closed
// by the user, the panel leaves the model, so the window rebuilt later does not show it again and the next opening is a
// new one.
bool TakeOwnPanelEvent(UiModel& model, std::string_view elementId, std::string_view entry);

// At a reading of the catalog: ids not listed at the last reading join the new ones (none at the first reading, when
// everything is new), and ids gone from the catalog are forgotten. Returns the new ids in the catalog. An empty list
// (a catalog not read) changes nothing.
std::vector<std::string> NoteCatalogIds(Settings& state, std::span<const std::string> ids);
// The element was opened: it is no longer new. True when it was.
bool MarkCatalogItemSeen(Settings& state, std::string_view id);

}  // namespace ampify
