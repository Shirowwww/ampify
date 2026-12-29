#include "mods.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

#include "../kit/kit_layout.hpp"
#include "../kit/reload.hpp"
#include "../extensions/manifest.hpp"
#include "../extensions/permissions.hpp"
#include "../base/settings.hpp"
#include "../base/settings_catalog.hpp"
#include "../base/shortcut.hpp"
#include "../base/text_util.hpp"

namespace ampify::uirender {

namespace fs = std::filesystem;

namespace {

bool IsIdOf(ElementKind kind, const std::string& id, std::string& error) {
    if (IsElementId(id)) return true;
    error = "invalid " + std::string(ToString(kind)) + " id: " + id;
    return false;
}

bool IsDeclaredKey(const std::string& key, std::string& error) {
    bool valid = IsDeclarableSettingKey(key);
    if (!valid) error = "invalid setting key: " + key;
    return valid;
}

bool RequestRestart(const fs::path& kit, const std::string& id, std::string& error) {
    return AppendReloadRequests(kit, {ReloadLine({ReloadRequest::Action::Restart, id})}, error);
}

// settings.txt holds one value per line.
std::string OneLine(std::string value) {
    std::replace_if(value.begin(), value.end(), [](char c) { return c == '\r' || c == '\n'; }, ' ');
    return value;
}

// The valid manifests of a kind in one folder of the kit (extensions, themes), with their folder.
std::vector<Manifest> ReadManifests(const fs::path& root, ElementKind kind) {
    std::vector<Manifest> manifests;
    std::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(root, ec)) {
        std::string folder = PathToUtf8(entry.path().filename());
        if (folder.empty() || folder[0] == '.' || !entry.is_directory(ec)) continue;
        std::optional<std::string> text = ReadWholeFile(entry.path() / "manifest.json");
        if (!text) continue;
        ManifestResult result = ParseManifest(*text, folder, kKitApiMajor, [&](const std::string& file) {
            std::error_code fileError;
            return fs::is_regular_file(entry.path() / file, fileError);
        });
        if (result.manifest && result.manifest->kind == kind) manifests.push_back(std::move(*result.manifest));
    }
    return manifests;
}

ModEntry EntryOf(const Manifest& manifest) {
    ModEntry entry;
    entry.id = manifest.id;
    entry.kind = manifest.kind;
    entry.name = manifest.name.empty() ? manifest.id : manifest.name;
    entry.description = manifest.description;
    entry.translations = manifest.translations;
    return entry;
}

void SortByName(std::vector<ModEntry>& entries) {
    std::sort(entries.begin(), entries.end(), [](const ModEntry& a, const ModEntry& b) {
        return a.name == b.name ? a.id < b.id : a.name < b.name;
    });
}

}  // namespace

const std::string& ModEntry::NameIn(const std::string& language) const {
    auto found = translations.find(language);
    return found == translations.end() ? name : found->second.name;
}

const std::string& ModEntry::DescriptionIn(const std::string& language) const {
    auto found = translations.find(language);
    return found == translations.end() ? description : found->second.description;
}

std::vector<ModEntry> ListMods(const fs::path& kit) {
    std::vector<ModEntry> mods;
    Settings settings;
    settings.Load(kit / kSettingsFile);

    for (const Manifest& manifest : ReadManifests(kit / "extensions", ElementKind::Extension)) {
        ModEntry mod = EntryOf(manifest);
        mod.enabled = IsElementOn(settings, mod.Ref());
        mod.settings = manifest.settings;
        for (const SettingSpec& spec : mod.settings) {
            mod.values.push_back(settings.GetString(mod.Ref().SettingsPrefix() + spec.key, spec.defaultValue));
        }
        mods.push_back(std::move(mod));
    }
    SortByName(mods);
    return mods;
}

std::string ShortcutTakenBy(const std::vector<ModEntry>& mods, const std::string& id, const std::string& key,
                            const std::string& keys, const std::string& language) {
    for (const ModEntry& mod : mods) {
        const bool same = mod.id == id;
        if (!same && !mod.enabled) continue;
        for (std::size_t i = 0; i < mod.settings.size(); ++i) {
            const SettingSpec& spec = mod.settings[i];
            if (spec.type != SettingSpec::Type::Shortcut || (same && spec.key == key)) continue;
            std::optional<ShortcutKeys> held = ReadShortcut(mod.values[i]);  // settings.txt may be written by hand
            if (!held || ShortcutText(*held) != keys) continue;
            if (!same) return mod.NameIn(language);
            auto local = mod.translations.find(language);
            if (local == mod.translations.end()) return spec.label;
            auto label = local->second.settings.find(spec.key);
            return label == local->second.settings.end() ? spec.label : label->second;
        }
    }
    return {};
}

bool IsModOn(const fs::path& kit, const std::string& id) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    return IsElementOn(settings, {ElementKind::Extension, id});
}

std::vector<ModEntry> ListThemes(const fs::path& kit) {
    std::vector<ModEntry> themes;
    for (const Manifest& manifest : ReadManifests(kit / "themes", ElementKind::Theme)) themes.push_back(EntryOf(manifest));
    SortByName(themes);
    return themes;
}

bool ChooseTheme(const fs::path& kit, const std::string& id, std::string& error) {
    if (!id.empty() && !IsIdOf(ElementKind::Theme, id, error)) return false;
    return Settings::UpdateFile(kit / kSettingsFile, [&id](Settings& settings) {
        std::string scheme = settings.GetString(kThemeSchemeKey, "");
        bool keep = scheme == "auto" || (!id.empty() && ActiveThemeId(settings) == id);
        settings.Set(kThemeActiveKey, id.empty() ? "none" : id);
        if (!keep) settings.Remove(kThemeSchemeKey);
    }, error);
}

namespace {

// The same rule as theme::ParseAccent, which this library cannot call: ampify_theme links ampify_core, not the reverse.
std::optional<std::string> NormalizeAccent(std::string_view text) {
    if (!text.empty() && text.front() == '#') text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    std::string digits;
    for (char c : text) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
        digits.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return digits;
}

}  // namespace

std::string ChosenAccent(const fs::path& kit) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    std::string value = settings.GetString(kThemeAccentKey, "");
    if (value == kArtworkAccent) return value;
    return NormalizeAccent(value).value_or("");
}

std::string AccentFieldText(const std::string& accent) {
    return accent.empty() || accent == kArtworkAccent ? std::string() : "#" + accent;
}

bool ChooseAccent(const fs::path& kit, const std::string& accent, std::string& error) {
    std::optional<std::string> digits = accent.empty() ? std::optional<std::string>("")
                                       : accent == kArtworkAccent ? std::optional<std::string>(accent)
                                                                  : NormalizeAccent(accent);
    if (!digits) {
        error = "accent expects RRGGBB or #RRGGBB: " + accent;
        return false;
    }
    return Settings::UpdateFile(kit / kSettingsFile, [&digits](Settings& settings) {
        if (digits->empty()) {
            settings.Remove(kThemeAccentKey);
        } else {
            settings.Set(kThemeAccentKey, *digits);
        }
    }, error);
}

const std::vector<AccentPreset>& AccentPresets() {
    static const std::vector<AccentPreset> presets = {
        {"FA2D48", "accent.pink"},  {"FF3B30", "accent.red"},  {"FF9F0A", "accent.orange"},
        {"FFD60A", "accent.yellow"}, {"1ED760", "accent.green"}, {"30B0C7", "accent.teal"},
        {"0A84FF", "accent.blue"},  {"BF5AF2", "accent.purple"}};
    return presets;
}

bool WriteSetting(const fs::path& kit, const std::string& key, const std::string& value, std::string& error) {
    return Settings::UpdateFile(kit / kSettingsFile, key, value, error);
}

bool SwitchMod(const fs::path& kit, const std::string& id, bool enabled, std::string& error) {
    if (!IsIdOf(ElementKind::Extension, id, error)) return false;
    bool written = Settings::UpdateFile(kit / kSettingsFile, [&](Settings& settings) {
        settings.Set(ElementRef{ElementKind::Extension, id}.EnabledKey(), enabled ? "1" : "0");
        if (!enabled) return;
        for (const Manifest& manifest : ReadManifests(kit / "extensions", ElementKind::Extension)) {
            if (manifest.id == id) SwitchOnServices(settings, manifest.permissions);
        }
    }, error);
    if (!written) return false;
    const auto action = enabled ? ReloadRequest::Action::Start : ReloadRequest::Action::Stop;
    return AppendReloadRequests(kit, {ReloadLine({action, id})}, error);
}

// An extension restarts with its new value; the theme service sees settings.txt change and applies the theme and the
// snippets again.
bool SetElementSetting(const fs::path& kit, const ElementRef& element, const std::string& key, const std::string& value,
                       std::string& error) {
    if (!IsIdOf(element.kind, element.id, error) || !IsDeclaredKey(key, error)) return false;
    if (!WriteSetting(kit, element.SettingsPrefix() + key, OneLine(value), error)) return false;
    return element.kind != ElementKind::Extension || RequestRestart(kit, element.id, error);
}

std::string ActiveThemeId(const fs::path& kit) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    return ampify::ActiveThemeId(settings);
}

std::optional<ModEntry> ActiveThemeSettings(const fs::path& kit) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    std::string id = ActiveThemeId(kit);
    if (id.empty() || !IsElementId(id)) return std::nullopt;
    std::optional<std::string> text = ReadWholeFile(kit / "themes" / id / "manifest.json");
    if (!text) return std::nullopt;
    // The settings show even when another field of the manifest is wrong, and a bad translation leaves the English.
    const Manifest manifest = ParseManifest(*text, id, kKitApiMajor, nullptr).partial;
    if (manifest.settings.empty()) return std::nullopt;
    ModEntry theme;
    theme.id = id;
    theme.kind = ElementKind::Theme;
    theme.name = manifest.name.empty() ? id : manifest.name;
    theme.translations = manifest.translations;
    theme.settings = manifest.settings;
    for (const SettingSpec& spec : theme.settings) {
        theme.values.push_back(SettingValue(spec, settings.Get(theme.Ref().SettingsPrefix() + spec.key)));
    }
    return theme;
}

std::vector<ModEntry> EnabledSnippetSettings(const fs::path& kit) {
    Settings settings;
    settings.Load(kit / kSettingsFile);
    std::vector<ModEntry> snippets;
    for (const Manifest& manifest : ReadManifests(kit / "snippets", ElementKind::Snippet)) {
        if (manifest.settings.empty() || !IsElementOn(settings, manifest.Ref())) continue;
        ModEntry snippet = EntryOf(manifest);
        snippet.enabled = true;
        snippet.settings = manifest.settings;
        for (const SettingSpec& spec : snippet.settings) {
            snippet.values.push_back(SettingValue(spec, settings.Get(snippet.Ref().SettingsPrefix() + spec.key)));
        }
        snippets.push_back(std::move(snippet));
    }
    SortByName(snippets);
    return snippets;
}

namespace {

// A kind that declares settings, from its name.
std::optional<ElementKind> SettingKindNamed(std::string_view name) {
    std::optional<ElementKind> kind = KindNamed(name);
    return kind && TraitsOf(*kind).declaresSettings ? kind : std::nullopt;
}

// The value as settings.txt keeps it when it fits the spec. An empty one is a shortcut turned off.
std::optional<std::string> AcceptedValue(const SettingSpec& spec, const std::string& value) {
    if (spec.type == SettingSpec::Type::Text) {
        bool oneLine = value.find_first_of("\r\n") == std::string::npos;
        return oneLine && value.size() <= kMaxSettingText ? std::optional<std::string>(value) : std::nullopt;
    }
    if (!SettingProblem(spec, value).empty()) return std::nullopt;
    return SettingValue(spec, value);
}

}  // namespace

std::optional<ModEntry> ElementSettings(const fs::path& kit, std::string_view kind, const std::string& id) {
    std::optional<ElementKind> element = SettingKindNamed(kind);
    if (!element || !IsElementId(id)) return std::nullopt;
    for (const Manifest& manifest : ReadManifests(kit / TraitsOf(*element).folder, *element)) {
        if (manifest.id != id || manifest.settings.empty()) continue;
        Settings settings;
        settings.Load(kit / kSettingsFile);
        ModEntry entry = EntryOf(manifest);
        entry.settings = manifest.settings;
        std::string prefix = entry.Ref().SettingsPrefix();
        // Not IsElementOn: the card has always shown an element without its key as off.
        entry.enabled = settings.GetBool(entry.Ref().EnabledKey(), false);
        for (const SettingSpec& spec : entry.settings) {
            entry.values.push_back(SettingValue(spec, settings.Get(prefix + spec.key)));
        }
        return entry;
    }
    return std::nullopt;
}

bool ChangeElementSetting(const fs::path& kit, std::string_view kind, const std::string& id, const std::string& key,
                          const std::string& value, std::string& error) {
    std::optional<ModEntry> element = ElementSettings(kit, kind, id);
    if (!element) {
        error = "no installed " + std::string(kind) + " \"" + id + "\" declares settings";
        return false;
    }
    auto spec = std::find_if(element->settings.begin(), element->settings.end(),
                             [&key](const SettingSpec& candidate) { return candidate.key == key; });
    if (spec == element->settings.end()) {
        error = "\"" + id + "\" has no setting \"" + key + "\"";
        return false;
    }
    std::optional<std::string> accepted = AcceptedValue(*spec, value);
    if (!accepted) {
        error = "\"" + value + "\" does not fit the setting \"" + key + "\" of \"" + id + "\"";
        return false;
    }
    return SetElementSetting(kit, element->Ref(), key, *accepted, error);
}

namespace {

// One write for all of them, so an extension restarts once and a theme applies once.
bool WriteElementValues(const fs::path& kit, const ModEntry& element, const ElementValues& values, std::string& error,
                        ElementValues* before) {
    const std::string prefix = element.Ref().SettingsPrefix();
    const bool written = Settings::UpdateFile(kit / kSettingsFile, [&](Settings& settings) {
        for (const auto& [key, value] : values) {
            if (before) (*before)[key] = settings.Get(prefix + key);
            if (value) {
                settings.Set(prefix + key, OneLine(*value));
            } else {
                settings.Remove(prefix + key);
            }
        }
    }, error);
    if (!written || element.kind != ElementKind::Extension) return written;
    return RequestRestart(kit, element.id, error);
}

}  // namespace

bool ChangeElementValues(const fs::path& kit, std::string_view kind, const std::string& id,
                         const std::map<std::string, std::string>& values, std::string& error, ElementValues* before) {
    std::optional<ModEntry> element = ElementSettings(kit, kind, id);
    if (!element) {
        error = "no installed " + std::string(kind) + " \"" + id + "\" declares settings";
        return false;
    }
    ElementValues accepted;
    for (const auto& [key, value] : values) {
        auto spec = std::find_if(element->settings.begin(), element->settings.end(),
                                 [&key](const SettingSpec& candidate) { return candidate.key == key; });
        if (spec == element->settings.end()) {
            error = "\"" + id + "\" has no setting \"" + key + "\"";
            return false;
        }
        std::optional<std::string> fit = AcceptedValue(*spec, value);
        if (!fit) {
            error = "\"" + value + "\" does not fit the setting \"" + key + "\" of \"" + id + "\"";
            return false;
        }
        accepted[key] = *fit;
    }
    return WriteElementValues(kit, *element, accepted, error, before);
}

bool ResetElementValues(const fs::path& kit, std::string_view kind, const std::string& id,
                        const std::vector<std::string>& keys, std::string& error, ElementValues* before) {
    std::optional<ModEntry> element = ElementSettings(kit, kind, id);
    if (!element) {
        error = "no installed " + std::string(kind) + " \"" + id + "\" declares settings";
        return false;
    }
    std::vector<std::string> removed = keys;
    if (removed.empty()) {
        for (const SettingSpec& spec : element->settings) removed.push_back(spec.key);
    }
    for (const std::string& key : removed) {
        bool declared = std::any_of(element->settings.begin(), element->settings.end(),
                                    [&key](const SettingSpec& spec) { return spec.key == key; });
        if (!declared) {
            error = "\"" + id + "\" has no setting \"" + key + "\"";
            return false;
        }
    }
    ElementValues defaults;
    for (const std::string& key : removed) defaults[key] = std::nullopt;
    return WriteElementValues(kit, *element, defaults, error, before);
}

bool PutBackElementValues(const fs::path& kit, std::string_view kind, const std::string& id,
                          const ElementValues& before, std::string& error) {
    const std::optional<ModEntry> element = ElementSettings(kit, kind, id);
    if (!element) {
        error = "no installed " + std::string(kind) + " \"" + id + "\" declares settings";
        return false;
    }
    return WriteElementValues(kit, *element, before, error, nullptr);
}

}  // namespace ampify::uirender
