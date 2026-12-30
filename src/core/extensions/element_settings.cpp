#include "element_settings.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "../base/i18n.hpp"
#include "../base/json.hpp"
#include "../base/settings.hpp"
#include "../base/text_util.hpp"

namespace ampify::settings_panel {

namespace {

// The words of a search: the text cut at spaces, each one as FoldedText gives it.
std::vector<std::string> WordsOf(std::string_view text) {
    std::vector<std::string> words;
    std::string word;
    for (char c : FoldedText(text)) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!word.empty()) words.push_back(std::move(word));
            word.clear();
        } else {
            word += c;
        }
    }
    if (!word.empty()) words.push_back(std::move(word));
    return words;
}

// A text as settings.txt keeps it: one line, no spaces at either end, at most 200 characters.
bool FitsSettingText(const std::string& text) {
    return CodePointCount(text) <= kMaxSettingText && KeepsItsValue(text);
}

// The value a file gives for one setting, as settings.txt keeps it; nothing when its type or range does not fit.
std::optional<std::string> StoredValue(const SettingSpec& spec, const Json& value) {
    switch (spec.type) {
        case SettingSpec::Type::Toggle: {
            const bool* on = value.AsBool();
            if (!on) return std::nullopt;
            return std::string(*on ? "true" : "false");
        }
        case SettingSpec::Type::Number: {
            const double* number = value.AsNumber();
            if (!number || !std::isfinite(*number)) return std::nullopt;
            if ((spec.min && *number < *spec.min) || (spec.max && *number > *spec.max)) return std::nullopt;
            return ShortestNumberText(*number);
        }
        case SettingSpec::Type::Choice: {
            const std::string* text = value.AsString();
            if (!text || std::find(spec.options.begin(), spec.options.end(), *text) == spec.options.end()) {
                return std::nullopt;
            }
            return *text;
        }
        case SettingSpec::Type::Text: {
            const std::string* text = value.AsString();
            if (!text || !FitsSettingText(*text)) return std::nullopt;
            return *text;
        }
        case SettingSpec::Type::Shortcut: {
            const std::string* text = value.AsString();
            if (!text || !SettingProblem(spec, *text).empty()) return std::nullopt;
            return SettingValue(spec, *text);
        }
    }
    return std::nullopt;
}

// The value of a setting as a file holds it: a switch, a number, or a text.
Json TypedValue(const SettingSpec& spec, const std::string& stored) {
    switch (spec.type) {
        case SettingSpec::Type::Toggle: return Json(stored == "true");
        case SettingSpec::Type::Number: return Json(std::strtod(stored.c_str(), nullptr));
        case SettingSpec::Type::Choice:
        case SettingSpec::Type::Shortcut:
        case SettingSpec::Type::Text: break;
    }
    return Json(stored);
}

const std::string* TextField(const Json& object, std::string_view key) {
    const Json* field = object.Find(key);
    return field ? field->AsString() : nullptr;
}

// Fills `refusal` and gives false, so a check can end with `return Refuse(...)`.
bool Refuse(ImportRefusal& refusal, const char* reason, std::string detail = {}) {
    refusal = {reason, std::move(detail)};
    return false;
}

// The format, version, kind and id of a file: they must be those of the element that is asked for.
bool CheckHeader(const Json& root, std::string_view kind, std::string_view id, ImportRefusal& refusal) {
    const std::string* format = TextField(root, "format");
    const Json* versionField = root.Find("version");
    const double* version = versionField ? versionField->AsNumber() : nullptr;
    if (!format || *format != kFileFormat || !version) return Refuse(refusal, "settings.refusedNotSettings");
    if (*version != kFileVersion) return Refuse(refusal, "settings.refusedVersion", ShortestNumberText(*version));
    const std::string* fileKind = TextField(root, "kind");
    const std::string* fileId = TextField(root, "id");
    if (!fileKind || *fileKind != kind || !fileId || *fileId != id) {
        return Refuse(refusal, "settings.refusedOtherElement");
    }
    return true;
}

}  // namespace

std::vector<SettingGroup> GroupSettings(const std::vector<SettingSpec>& settings) {
    std::vector<SettingGroup> groups;
    SettingGroup plain;
    for (size_t index = 0; index < settings.size(); index++) {
        if (settings[index].group.empty()) plain.settings.push_back(index);
    }
    if (!plain.settings.empty()) groups.push_back(std::move(plain));
    for (size_t index = 0; index < settings.size(); index++) {
        const std::string& name = settings[index].group;
        if (name.empty()) continue;
        auto found = std::find_if(groups.begin(), groups.end(), [&](const SettingGroup& g) { return g.name == name; });
        if (found == groups.end()) {
            groups.push_back(SettingGroup{name, {}});
            found = groups.end() - 1;
        }
        found->settings.push_back(index);
    }
    return groups;
}

std::vector<size_t> MatchingSettings(const std::vector<SettingText>& texts, std::string_view query) {
    std::vector<std::string> words = WordsOf(query);
    std::vector<size_t> found;
    for (size_t index = 0; index < texts.size(); index++) {
        std::string haystack = FoldedText(texts[index].label + " " + texts[index].description);
        bool all = std::all_of(words.begin(), words.end(),
                               [&](const std::string& word) { return haystack.find(word) != std::string::npos; });
        if (all) found.push_back(index);
    }
    return found;
}

std::map<std::string, std::string> DefaultValues(const std::vector<SettingSpec>& settings) {
    std::map<std::string, std::string> defaults;
    for (const SettingSpec& spec : settings) defaults[spec.key] = spec.defaultValue;
    return defaults;
}

std::string ExportSettings(std::string_view kind, std::string_view id, const std::vector<SettingSpec>& settings,
                           const std::map<std::string, std::string>& values) {
    Json::Object entries;
    for (const SettingSpec& spec : settings) {
        auto found = values.find(spec.key);
        std::optional<std::string> stored =
            found == values.end() ? std::nullopt : std::optional<std::string>(found->second);
        entries.emplace_back(spec.key, TypedValue(spec, SettingValue(spec, stored)));
    }
    Json root(Json::Object{{"format", Json(std::string(kFileFormat))},
                           {"version", Json(static_cast<double>(kFileVersion))},
                           {"kind", Json(std::string(kind))},
                           {"id", Json(std::string(id))},
                           {"values", Json(std::move(entries))}});
    return root.Dump();
}

std::vector<bool> ChangedSettings(const std::vector<SettingSpec>& settings, const std::vector<std::string>& values) {
    std::vector<bool> changed(settings.size(), false);
    for (size_t index = 0; index < settings.size() && index < values.size(); index++) {
        // The default as settings.txt would keep it: a manifest's 8.0 is the 8 a slider writes.
        changed[index] = values[index] != SettingValue(settings[index], settings[index].defaultValue);
    }
    return changed;
}

std::string RefusalText(const ImportRefusal& refusal) {
    return i18n::Text(refusal.reason, {{"name", refusal.detail}, {"version", refusal.detail}});
}

std::optional<std::map<std::string, std::string>> ImportSettings(std::string_view text, std::string_view kind,
                                                                 std::string_view id,
                                                                 const std::vector<SettingSpec>& settings,
                                                                 ImportRefusal& refusal) {
    if (text.size() > kMaxFileBytes) {
        Refuse(refusal, "settings.refusedTooBig");
        return std::nullopt;
    }
    std::optional<Json> root = Json::Parse(text, nullptr, Json::DuplicateKeys::Refuse);
    const Json* values = root && root->IsObject() ? root->Find("values") : nullptr;
    if (root && root->IsObject() && !CheckHeader(*root, kind, id, refusal)) return std::nullopt;
    if (!values || !values->AsObject()) {
        Refuse(refusal, "settings.refusedNotSettings");
        return std::nullopt;
    }
    std::map<std::string, std::string> accepted;
    for (const auto& [key, value] : *values->AsObject()) {
        auto spec = std::find_if(settings.begin(), settings.end(), [&](const SettingSpec& s) { return s.key == key; });
        std::optional<std::string> stored = spec == settings.end() ? std::nullopt : StoredValue(*spec, value);
        if (!stored) {
            Refuse(refusal, spec == settings.end() ? "settings.refusedUnknown" : "settings.refusedWrongValue", key);
            return std::nullopt;
        }
        accepted[key] = *stored;
    }
    return accepted;
}

}  // namespace ampify::settings_panel
