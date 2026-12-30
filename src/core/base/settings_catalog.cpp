#include "settings_catalog.hpp"

#include <algorithm>
#include <cstdlib>

#include "release_facts.hpp"
#include "../integrations/remote_http.hpp"
#include "../kit/launch_flags.hpp"
#include "../ui/sidebar_width.hpp"
#include "text_util.hpp"

namespace ampify {

namespace {

using K = SettingKind;
using F = SettingFormat;

KitSetting Toggle(std::string_view key, std::string_view fallback) {
    return {.key = key, .kind = K::Toggle, .fallback = fallback};
}

// Every text names its format, so a new one cannot go unchecked by oversight.
KitSetting Text(std::string_view key, std::string_view note, SettingFormat format) {
    return {.key = key, .note = note, .format = format};
}

KitSetting Choice(std::string_view key, std::string_view label, std::string_view help,
                  std::vector<SettingOption> options) {
    std::string_view fallback = options.front().value;  // the first value the page shows is the default
    return {.key = key,
            .kind = K::Choice,
            .fallback = fallback,
            .options = std::move(options),
            .labelKey = label,
            .helpKey = help};
}

// A row that came with `release`: the settings page marks it "New" after the update that brings it.
KitSetting Since(KitSetting row, std::string_view release) {
    row.since = release;
    return row;
}

// All the lines (the default, as Apple shows them), or 0 to 5 of them.
std::vector<SettingOption> LyricLineOptions() {
    return {{"all", "tweaks.lyricsLines.all"}, {"0", "tweaks.lyricsLines.0"}, {"1", "tweaks.lyricsLines.1"},
            {"2", "tweaks.lyricsLines.2"},     {"3", "tweaks.lyricsLines.3"}, {"4", "tweaks.lyricsLines.4"},
            {"5", "tweaks.lyricsLines.5"}};
}

const std::vector<KitSetting>& Fixed() {
    static const std::vector<KitSetting> rows{
        Text(kThemeActiveKey, "no theme", F::ElementId),
        Text(kThemeSchemeKey, "the theme's default scheme", F::SchemeName),
        Text(kThemeScheduleKey, "no schedule", F::Schedule),
        Text(kThemeAccentKey, "the theme's own accent", F::Accent),
        Choice(kGlassChoiceKey, "glass.title", "glass.help",
                    {{"full", "glass.full"}, {"balanced", "glass.balanced"}, {"eco", "glass.eco"}}),
        Toggle(kLiveReloadKey, "1"),
        Toggle(kInspectKey, "0"),
        Toggle(kXamlWatcherKey, "0"),
        {.key = kCatalogUrlKey, .fallback = kDefaultCatalogUrl, .format = F::CatalogAddress},
        Text(kLaunchFlagsKey, "no argument", F::LaunchFlags),
        Toggle(kCheckKitUpdateKey, "0"),
        Choice(kKitUpdateKey, "update.title", "update.help",
                    {{"auto", "update.auto"}, {"ask", "update.ask"}, {"off", "update.off"}}),
        Toggle(kExposeApiKey, "1"),
        Toggle(kDiscordKey, "0"),
        Toggle(kTrayKey, "0"),
        Toggle(kRemoteKey, "0"),
        {.key = kRemotePortKey, .kind = K::Integer, .fallback = "8974", .low = 1024, .high = 65535},
        {.key = kRemoteTokenKey,
         .note = "created when the remote is turned on",
         .secret = true,
         .format = F::RemoteToken},
        Toggle(kMidiKey, "0"),
        {.key = kMidiDeviceKey, .kind = K::Integer, .fallback = "0", .low = 0, .high = 255},
        Text(kMidiMapKey, "no key linked", F::MidiMap),
        Text(kPlaybarOrderKey, "Apple's order", F::Any),
        Text(kSidebarEntriesOrderKey, "the order the entries were added in", F::Any),
        Text(kPlaylistOrderKey, "Apple's order (by name)", F::Any),
        {.key = kSidebarWidthKey, .kind = K::Integer, .fallback = "0", .low = 0, .high = kSidebarWidthMax},
        Toggle(kPlayerAppleKey, "1"),
        Toggle(kPlayerAppleCommandsKey, "0"),
        {.key = kGainCeilingSetting, .kind = K::Number, .fallback = "6", .low = 0, .high = 12},
        Choice(kPlayerModeKey, "tweaks.player", "tweaks.playerHelp",
                    {{"window", "tweaks.player.window"},
                     {"replace", "tweaks.player.replace"},
                     {"screen", "tweaks.player.screen"}}),
        Choice(kPlayerControlsKey, "tweaks.playerControls", "tweaks.playerControlsHelp",
                    {{"shown", "tweaks.playerControls.shown"}, {"hidden", "tweaks.playerControls.hidden"}}),
        Choice(kCloseKey, "tweaks.close", "tweaks.closeHelp",
                    {{"quit", "tweaks.close.quit"}, {"tray", "tweaks.close.tray"}}),
        Choice(kNetworkKey, "tweaks.network", "tweaks.networkHelp",
                    {{"ipv4-first", "tweaks.network.ipv4"}, {"system", "tweaks.network.system"}}),
        Choice(kProxyKey, "tweaks.proxy", "tweaks.proxyHelp",
                    {{"system", "tweaks.proxy.system"}, {"no-autodetect", "tweaks.proxy.noAutodetect"}}),
        Choice(kArtworkKey, "tweaks.artwork", "tweaks.artworkHelp",
                    {{"sharp", "tweaks.artwork.sharp"}, {"apple", "tweaks.artwork.apple"}}),
        Choice(kMarqueeKey, "tweaks.marquee", "tweaks.marqueeHelp",
                    {{"hover", "tweaks.marquee.hover"}, {"off", "tweaks.marquee.off"}}),
        Since(Choice(kSidebarSelectionKey, "tweaks.sidebarSelection", "tweaks.sidebarSelectionHelp",
                     {{"cross", "tweaks.sidebarSelection.cross"}, {"apple", "tweaks.sidebarSelection.apple"}}),
              "1.8.0"),
        Choice(kSidebarKey, "tweaks.sidebar", "tweaks.sidebarHelp",
                    {{"open", "tweaks.sidebar.open"}, {"hover", "tweaks.sidebar.hover"}}),
        Choice(kFreezeLogKey, "tweaks.watchdog", "tweaks.watchdogHelp", {{"on", "ui.on"}, {"off", "ui.off"}}),
        Choice(kOrphanAgentKey, "tweaks.orphan", "tweaks.orphanHelp",
                    {{"on", "tweaks.orphan.on"}, {"off", "ui.off"}}),
        Since(Choice(kLicenceFileKey, "tweaks.licence", "tweaks.licenceHelp",
                    {{"on", "tweaks.licence.on"}, {"off", "ui.off"}}), "2.0.0"),
        Choice(kSongRoomKey, "tweaks.songRoom", "tweaks.songRoomHelp",
                    {{"theme", "tweaks.songRoom.theme"},
                     {"wider", "tweaks.songRoom.wider"},
                     {"widest", "tweaks.songRoom.widest"}}),
        Since(Choice(kPanelGapKey, "tweaks.panelGap", "tweaks.panelGapHelp",
                     {{"theme", "tweaks.songRoom.theme"},
                      {"none", "tweaks.panelGap.none"},
                      {"small", "tweaks.panelGap.small"},
                      {"medium", "tweaks.panelGap.medium"},
                      {"large", "tweaks.panelGap.large"}}),
              "1.8.8"),
        Since(Choice(kPanelCornersKey, "tweaks.panelCorners", "tweaks.panelCornersHelp",
                     {{"theme", "tweaks.songRoom.theme"},
                      {"square", "tweaks.panelCorners.square"},
                      {"slight", "tweaks.panelCorners.slight"},
                      {"round", "tweaks.panelCorners.round"},
                      {"rounder", "tweaks.panelCorners.rounder"}}),
              "1.8.8"),
        Choice(kPlaybarKey, "tweaks.playbar", "tweaks.playbarHelp",
                    {{"theme", "tweaks.playbar.theme"},
                     {"top", "tweaks.playbar.top"},
                     {"bottom", "tweaks.playbar.bottom"},
                     {"centred", "tweaks.playbar.centred"}}),
        Choice(kTopbarKey, "tweaks.topbar", "tweaks.topbarHelp",
                    {{"off", "tweaks.topbar.off"}, {"search", "tweaks.topbar.search"}}),
        Choice(kLyricsBeforeKey, "tweaks.lyricsBefore", "tweaks.lyricsBeforeHelp", LyricLineOptions()),
        Choice(kLyricsAfterKey, "tweaks.lyricsAfter", "tweaks.lyricsAfterHelp", LyricLineOptions()),
        Choice(kLyricsFillKey, "tweaks.lyricsFill", "tweaks.lyricsFillHelp",
                    {{"soft", "tweaks.lyricsFill.soft"},
                     {"smooth", "tweaks.lyricsFill.smooth"},
                     {"apple", "tweaks.lyricsFill.apple"}}),
        Since(Choice(kLyricsEmphasisKey, "tweaks.lyricsEmphasis", "tweaks.lyricsEmphasisHelp",
                     {{"auto", "tweaks.lyricsEmphasis.auto"},
                      {"always", "tweaks.lyricsEmphasis.always"},
                      {"never", "tweaks.lyricsEmphasis.never"}}),
              "1.6.8"),
        Choice(kAlbumClickKey, "tweaks.albumClick", "tweaks.albumClickHelp",
                    {{"expand", "tweaks.albumClick.expand"},
                     {"page", "tweaks.albumClick.page"},
                     {"colors", "tweaks.albumClick.colors"}}),
        Since(Choice(kLibraryStatusKey, "tweaks.libraryStatus", "tweaks.libraryStatusHelp",
                     {{"hover", "tweaks.libraryStatus.hover"}, {"always", "tweaks.libraryStatus.always"}}),
              "1.6.9"),
        Choice(kEntryKey, "entry.title", "entry.help", {{"sidebar", "entry.sidebar"}, {"header", "entry.header"}}),
        Text(kLanguageKey, "the Windows language", F::Language),
    };
    return rows;
}

// The element switches and the settings each element or theme declares in its manifest.
const std::vector<KitSetting>& Families() {
    static const std::vector<KitSetting> rows{
        Toggle("theme.parts.", "1"),
        Text("extensions.", "off, or the extension's own default", F::Any),
        Text("apps.", "off, or the app's own default", F::Any),
        Text("snippets.", "off", F::Any),
        Text("themes.", "the theme's own default", F::Any),
        // Its label is the output's name, which only Windows knows (win/audio/output_stereo.hpp).
        Choice(kAtmosOutputFamily, "", "", {{"apple", "sound.outputs.apple"}, {kAtmosOutputStereo, "sound.outputs.stereo"}}),
    };
    return rows;
}

bool HasSwitchSuffix(std::string_view family, std::string_view key) {
    constexpr std::string_view kSwitch = ".enabled";
    bool switches = family == "extensions." || family == "apps." || family == "snippets.";
    return switches && key.size() > kSwitch.size() && key.substr(key.size() - kSwitch.size()) == kSwitch;
}

const SettingOption* OptionOf(const KitSetting* row, std::string_view value) {
    if (!row) return nullptr;
    auto found = std::find_if(row->options.begin(), row->options.end(),
                              [&](const SettingOption& option) { return option.value == value; });
    return found == row->options.end() ? nullptr : &*found;
}

}  // namespace

std::span<const KitSetting> FixedKitSettings() { return Fixed(); }

std::span<const KitSetting> KitSettingFamilies() { return Families(); }

const KitSetting* FindKitSetting(std::string_view key) {
    for (const KitSetting& row : Fixed()) {
        if (row.key == key) return &row;
    }
    for (const KitSetting& family : Families()) {
        if (key.size() > family.key.size() && key.substr(0, family.key.size()) == family.key) return &family;
    }
    return nullptr;
}

std::optional<SettingKind> KindOfSetting(std::string_view key) {
    const KitSetting* row = FindKitSetting(key);
    if (!row) return std::nullopt;
    return HasSwitchSuffix(row->key, key) ? SettingKind::Toggle : row->kind;
}

int IntegerOf(std::string_view key, const std::optional<std::string>& stored) {
    const KitSetting* row = FindKitSetting(key);
    int fallback = row ? std::atoi(std::string(row->fallback).c_str()) : 0;
    if (!row || !stored || stored->empty()) return fallback;
    char* end = nullptr;
    long value = std::strtol(stored->c_str(), &end, 10);
    if (!end || *end != '\0' || value < row->low || value > row->high) return fallback;
    return static_cast<int>(value);
}

bool ToggleOf(const Settings& settings, std::string_view key) {
    const KitSetting* row = FindKitSetting(key);
    return settings.GetBool(std::string(key), row && row->fallback == "1");
}

std::string ChoiceOf(const Settings& settings, std::string_view key) {
    const KitSetting* row = FindKitSetting(key);
    if (!row) return {};
    std::string value = ToLowerAscii(settings.GetString(std::string(key), ""));
    return OptionOf(row, value) ? value : std::string(row->fallback);
}

bool IsOfferedValue(std::string_view key, std::string_view value) {
    const KitSetting* row = FindKitSetting(key);
    return row && row->kind == SettingKind::Choice && OptionOf(row, value);
}

std::string OfferedValues(std::string_view key) {
    const KitSetting* row = FindKitSetting(key);
    std::string joined;
    if (!row || row->kind != SettingKind::Choice) return joined;
    for (const SettingOption& option : row->options) joined += (joined.empty() ? "" : ", ") + std::string(option.value);
    return joined;
}

std::string ActiveThemeId(const Settings& settings) {
    std::string id = settings.GetString(kThemeActiveKey, "");
    return ToLowerAscii(id) == "none" ? std::string() : id;
}

bool IsSecretSetting(std::string_view key) {
    const KitSetting* row = FindKitSetting(key);
    if (row && row->secret) return true;
    if (!key.starts_with("extensions.") && !key.starts_with("apps.")) return false;
    std::string name = ToLowerAscii(key.substr(key.rfind('.') + 1));
    std::erase_if(name, [](char c) { return c == '_' || c == '-'; });
    constexpr std::string_view kEndings[] = {"apikey", "secret", "sessionkey", "session", "token", "password"};
    return std::any_of(std::begin(kEndings), std::end(kEndings), [&](std::string_view end) { return name.ends_with(end); });
}

bool FillDerivedSettings(Settings& settings, std::string_view key) {
    if (key != kRemoteKey || !ToggleOf(settings, kRemoteKey)) return false;
    std::optional<std::string> token = RemoteTokenToCreate(settings.Get(kRemoteTokenKey));
    return token && settings.Set(kRemoteTokenKey, *token);
}

std::optional<std::string> RemoteTokenToCreate(const std::optional<std::string>& stored) {
    if (stored && remote::IsValidToken(*stored)) return std::nullopt;
    return remote::NewToken();
}

}  // namespace ampify
