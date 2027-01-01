#include "whats_new.hpp"

#include <algorithm>

#include "../api/dispatch_names.hpp"
#include "../base/i18n.hpp"
#include "../base/settings_catalog.hpp"
#include "../base/settings_keys.hpp"
#include "../base/text_util.hpp"
#include "../ui/ui_model.hpp"
#include "../ui/ui_vocab.hpp"

namespace ampify {

namespace {

// The panel's name among its owner's popups: opened again, it replaces itself rather than adding one.
constexpr char kReleaseNotesPopup[] = "notes";
constexpr char kWelcomePopup[] = "looks";

// A list kept in one state.txt value, items joined by ','. Setting keys and element ids hold no comma.
std::vector<std::string> ListOf(const Settings& state, const char* key) {
    std::vector<std::string> items;
    const std::string value = state.GetString(key, "");
    std::string_view rest = TrimSpace(value);
    while (!rest.empty()) {
        std::size_t comma = rest.find(',');
        std::string_view item = TrimSpace(rest.substr(0, comma));
        if (!item.empty()) items.emplace_back(item);
        rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
    }
    return items;
}

void SetList(Settings& state, const char* key, const std::vector<std::string>& items) {
    std::string joined;
    for (const std::string& item : items) joined += (joined.empty() ? "" : ",") + item;
    state.Set(key, joined);
}

bool Holds(const std::vector<std::string>& items, std::string_view item) {
    return std::find(items.begin(), items.end(), item) != items.end();
}

// `code`, **bold** and [text](address) as their plain words.
std::string PlainInline(std::string_view text, bool keepCode = false) {
    std::string plain;
    for (std::size_t at = 0; at < text.size(); at++) {
        char c = text[at];
        if (c == '`' && !keepCode) continue;
        if (c == '*' && at + 1 < text.size() && text[at + 1] == '*') {
            at++;
            continue;
        }
        if (c == ']' && at + 1 < text.size() && text[at + 1] == '(') {
            std::size_t close = text.find(')', at);
            if (close != std::string_view::npos && plain.find('[') != std::string::npos) {
                plain.erase(plain.rfind('['), 1);
                at = close;
                continue;
            }
        }
        plain += c;
    }
    return plain;
}

// " (#47)" and " (#8, #9)" say nothing outside GitHub.
std::string WithoutIssues(std::string text) {
    constexpr std::string_view kOpens = " (#";
    for (std::size_t at = text.find(kOpens); at != std::string::npos; at = text.find(kOpens, at)) {
        const std::size_t close = text.find_first_not_of("#0123456789, ", at + kOpens.size());
        if (close != std::string::npos && text[close] == ')') text.erase(at, close + 1 - at);
        else at += kOpens.size();
    }
    return text;
}

bool IsLower(char c) { return c >= 'a' && c <= 'z'; }

// Where the first sentence of a list item ends, or what comes before its first colon: never inside `code` or parentheses,
// nor after an abbreviation (a small letter follows).
std::size_t LeadEnd(std::string_view item) {
    bool code = false;
    int depth = 0;
    for (std::size_t at = 0; at + 1 < item.size(); at++) {
        const char c = item[at];
        if (c == '`') code = !code;
        if (code) continue;
        if (c == '(') depth++;
        if (c == ')') depth--;
        if (depth > 0 || item[at + 1] != ' ') continue;
        const bool ends = (c == '.' || c == '!' || c == '?') && at + 2 < item.size() && !IsLower(item[at + 2]);
        if (c == ':' || ends) return at + 1;
    }
    return item.size();
}

void SplitItem(NoteBlock& block, std::string_view item) {
    const std::string plain = WithoutIssues(PlainInline(item, true));
    const std::size_t end = LeadEnd(plain);
    block.lead = plain.substr(0, end);
    if (block.lead.ends_with('.') || block.lead.ends_with(':')) block.lead.pop_back();
    block.rest = TrimSpace(std::string_view(plain).substr(end));
    if (!block.rest.empty() && IsLower(block.rest[0])) block.rest[0] = static_cast<char>(block.rest[0] - 'a' + 'A');
}

// "2.0.1 (2026-12-30)"
void SplitRelease(NoteBlock& block) {
    const std::size_t open = block.text.find(" (");
    block.lead = block.text.substr(0, open);
    if (open == std::string::npos || !block.text.ends_with(')')) return;
    block.rest = block.text.substr(open + 2, block.text.size() - open - 3);
}

}  // namespace

bool NoteReleaseStart(Settings& state, std::string_view current) {
    std::optional<std::string> ran = state.Get(kRanVersionKey);
    if (!ran) ran = state.Get(kElementsUpdatedKey);
    std::string last = ran ? std::string(TrimSpace(*ran)) : std::string();
    if (last == current) return false;
    state.Set(kPreviousVersionKey, last);
    state.Set(kRanVersionKey, std::string(current));
    state.Remove(kSettingsSeenKey);
    return true;
}

bool ReleaseNotesDue(const Settings& state, std::string_view current) {
    std::string previous = state.GetString(kPreviousVersionKey, "");
    if (state.GetString(kNotesShownKey, "") == current) return false;
    return !previous.empty() && CompareDottedVersions(previous, current) < 0;
}

void MarkReleaseNotesShown(Settings& state, std::string_view current) { state.Set(kNotesShownKey, std::string(current)); }

bool IsNewSince(std::string_view since, std::string_view previous, std::string_view current) {
    if (since.empty() || previous.empty()) return false;
    return CompareDottedVersions(since, previous) > 0 && CompareDottedVersions(since, current) <= 0;
}

bool IsNewSetting(const Settings& state, std::string_view key, std::string_view current) {
    const KitSetting* row = FindKitSetting(key);
    if (!row || row->key != key) return false;  // a family's keys have no release of their own
    if (!IsNewSince(row->since, state.GetString(kPreviousVersionKey, ""), current)) return false;
    return !Holds(ListOf(state, kSettingsSeenKey), key);
}

void MarkSettingSeen(Settings& state, std::string_view key) {
    std::vector<std::string> seen = ListOf(state, kSettingsSeenKey);
    if (Holds(seen, key)) return;
    seen.emplace_back(key);
    SetList(state, kSettingsSeenKey, seen);
}

std::string_view NotesSince(std::string_view changelog, std::string_view previous) {
    constexpr std::string_view kNextRelease = "\n## ";
    std::size_t end = changelog.find(kNextRelease);
    while (end != std::string_view::npos) {
        std::string_view heading = changelog.substr(end + kNextRelease.size());
        std::string_view version = heading.substr(0, heading.find_first_of(" \r\n"));
        if (previous.empty() || CompareDottedVersions(version, previous) <= 0) break;
        end = changelog.find(kNextRelease, end + 1);
    }
    return changelog.substr(0, end);
}

std::vector<NoteBlock> ParseReleaseNotes(std::string_view markdown) {
    std::vector<NoteBlock> blocks;
    std::string item;  // as written, the list item being read
    bool open = false;  // the last block takes the next line of text
    while (!markdown.empty()) {
        std::size_t end = markdown.find('\n');
        std::string_view line = TrimSpace(markdown.substr(0, end));
        markdown = end == std::string_view::npos ? std::string_view() : markdown.substr(end + 1);
        if (line.empty() || line == "##") {
            open = false;
        } else if (line.starts_with("## ")) {
            blocks.push_back({NoteBlock::Kind::Release, PlainInline(TrimSpace(line.substr(3)))});
            SplitRelease(blocks.back());
            open = false;
        } else if (line.starts_with("### ")) {
            blocks.push_back({NoteBlock::Kind::Heading, PlainInline(TrimSpace(line.substr(4)))});
            open = false;
        } else if (line.starts_with("- ") || line.starts_with("* ")) {
            item = TrimSpace(line.substr(2));
            blocks.push_back({NoteBlock::Kind::Bullet, PlainInline(item)});
            SplitItem(blocks.back(), item);
            open = true;
        } else if (open) {
            blocks.back().text += " " + PlainInline(line);
            if (blocks.back().kind == NoteBlock::Kind::Bullet) SplitItem(blocks.back(), item += " " + std::string(line));
        } else {
            blocks.push_back({NoteBlock::Kind::Paragraph, PlainInline(line)});
            open = true;
        }
    }
    auto isRelease = [](const NoteBlock& block) { return block.kind == NoteBlock::Kind::Release; };
    if (std::count_if(blocks.begin(), blocks.end(), isRelease) == 1) std::erase_if(blocks, isRelease);
    return blocks;
}

Json ReleaseNotesTree(std::span<const NoteBlock> blocks) {
    constexpr double kHeadingWeight = 600;
    constexpr double kReleaseSize = 18;
    constexpr std::size_t kMostBlocks = uivocab::kMaxTreeNodes - 1;  // the stack is a node too
    Json::Array children;
    for (const NoteBlock& block : blocks.first(std::min(blocks.size(), kMostBlocks))) {
        bool bullet = block.kind == NoteBlock::Kind::Bullet;
        Json node = Json::Object{{"type", "text"}, {"text", bullet ? "• " + block.text : block.text}};
        if (block.kind == NoteBlock::Kind::Heading || block.kind == NoteBlock::Kind::Release) node.Set("weight", kHeadingWeight);
        if (block.kind == NoteBlock::Kind::Release) node.Set("size", kReleaseSize);
        children.push_back(std::move(node));
    }
    return Json::Object{{"type", "stack"}, {"children", Json(std::move(children))}};
}

bool OpenReleaseNotes(UiModel& model, std::string_view version, std::string_view notes) {
    std::vector<NoteBlock> blocks = ParseReleaseNotes(notes);
    if (blocks.empty()) return false;
    model.SetTitle(kReleaseNotesOwner, i18n::Text("whatsNew.title", {{"version", version}}));
    model.SetPopup(kReleaseNotesOwner, kReleaseNotesPopup, ReleaseNotesTree(blocks));
    return true;
}

bool WelcomeDue(const Settings& state, const Settings& settings) {
    if (!state.GetString(kPreviousVersionKey, "").empty() || state.Get(kWelcomeShownKey)) return false;
    return !settings.Get(std::string(kThemeActiveKey));
}

void OpenWelcome(UiModel& model) {
    const std::string title = i18n::Text("welcome.title");
    model.SetTitle(kWelcomeOwner, title);
    model.SetPopup(kWelcomeOwner, kWelcomePopup, Json::Object{{"type", "text"}, {"text", title}});
}

bool TakeOwnPanelEvent(UiModel& model, std::string_view elementId, std::string_view entry) {
    const bool notes = elementId == kReleaseNotesOwner;
    if (!notes && elementId != kWelcomeOwner) return false;
    if (entry == dispatch::kPopupClose) {
        model.ClosePopup(std::string(elementId), notes ? kReleaseNotesPopup : kWelcomePopup);
    }
    return true;
}

std::vector<std::string> NoteCatalogIds(Settings& state, std::span<const std::string> ids) {
    if (ids.empty()) return {};
    const bool first = !state.Get(kMarketKnownKey).has_value();
    std::vector<std::string> known = ListOf(state, kMarketKnownKey);
    std::vector<std::string> fresh;
    for (const std::string& id : ListOf(state, kMarketNewKey)) {
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) fresh.push_back(id);
    }
    for (const std::string& id : ids) {
        if (!first && !Holds(known, id) && !Holds(fresh, id)) fresh.push_back(id);
    }
    SetList(state, kMarketKnownKey, std::vector<std::string>(ids.begin(), ids.end()));
    SetList(state, kMarketNewKey, fresh);
    return fresh;
}

bool MarkCatalogItemSeen(Settings& state, std::string_view id) {
    std::vector<std::string> fresh = ListOf(state, kMarketNewKey);
    auto found = std::find(fresh.begin(), fresh.end(), id);
    if (found == fresh.end()) return false;
    fresh.erase(found);
    SetList(state, kMarketNewKey, fresh);
    return true;
}

}  // namespace ampify
