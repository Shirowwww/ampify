// Shortcuts as text (src/core/base/shortcut.*), against tests/data/shortcuts.json: read by the kernel, by a script through
// Ampify.keyboard.normalize, and by tools/test_validate.py.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#include "../../src/core/base/json.hpp"
#include "../../src/core/base/shortcut.hpp"
#include "../../src/core/extensions/element_settings.hpp"
#include "../../src/core/extensions/manifest.hpp"
#include "../service_host.hpp"
#include "../support.hpp"
#include "../test.hpp"

namespace {

// One half of the table: what is written, then its normal form ("accepted") or why it is no shortcut ("refused").
ampify::Json::Object Table(const char* half) {
    std::ifstream in(std::filesystem::path(AMPIFY_SOURCE_DIR) / "tests" / "data" / "shortcuts.json", std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::optional<ampify::Json> table = ampify::Json::Parse(text);
    const ampify::Json* found = table ? table->Find(half) : nullptr;
    return found && found->AsObject() ? *found->AsObject() : ampify::Json::Object{};
}

ampify::SettingSpec Shortcut(const std::string& fallback) {
    ampify::SettingSpec spec;
    spec.key = "skip";
    spec.type = ampify::SettingSpec::Type::Shortcut;
    spec.defaultValue = fallback;
    return spec;
}

std::vector<std::string> ErrorsOfDefault(const std::string& json) {
    std::vector<std::string> errors;
    ampify::DeclaredSettings(R"({"id": "demo", "name": "Demo", "version": "0.1.0", "kind": "extension", "author": "Shirowwww",
        "description": "Example.", "kitApi": "1.0", "main": "main.js", "settings": [
        {"key": "skip", "label": "Skip", "type": "shortcut", "default": )" + json + "}]}", &errors);
    return errors;
}

}  // namespace

TEST_CASE(Shortcut_ReadsTheSharedTable) {
    const ampify::Json::Object accepted = Table("accepted");
    REQUIRE(!accepted.empty());
    for (const auto& [text, normal] : accepted) {
        std::optional<ampify::ShortcutKeys> keys = ampify::ReadShortcut(text);
        REQUIRE(keys.has_value());
        CHECK(ampify::ShortcutText(*keys) == *normal.AsString());
    }
    const ampify::Json::Object refused = Table("refused");
    REQUIRE(!refused.empty());
    for (const auto& [text, why] : refused) {
        std::string problem;
        CHECK(!ampify::ReadShortcut(text, &problem));
        CHECK(problem == *why.AsString());
    }
}

TEST_CASE(Shortcut_AScriptReadsTheSharedTableTheSameWay) {
    ampify::test::ServiceFixture<> f;
    const std::string accepted = ampify::Json(Table("accepted")).Dump();
    const std::string refused = ampify::Json(Table("refused")).Dump();
    auto element = f.Make("keys", "const good = " + accepted + ", bad = " + refused + R"(;
        for (const text of Object.keys(good)) {
            if (Ampify.keyboard.normalize(text) !== good[text]) Ampify.log("wrong " + text);
        }
        for (const text of Object.keys(bad)) {
            if (Ampify.keyboard.normalize(text) !== null) Ampify.log("wrong " + text);
        }
        Ampify.log("read " + Object.keys(good).length);)");
    CHECK(element->Start());
    CHECK(f.Logged("[keys] read " + std::to_string(Table("accepted").size())));
    CHECK(!f.Logged("[keys] wrong"));
}

TEST_CASE(Shortcut_TheKeysAreShownInTheInterfacesLanguage) {
    ampify::test::LanguageScope scope("en");
    CHECK(ampify::ShownShortcut("Ctrl+Alt+PageUp") == "Ctrl+Alt+Page Up");
    CHECK(ampify::ShownShortcut("F5") == "F5");
    ampify::i18n::SetLanguage("de");
    CHECK(ampify::ShownShortcut("Ctrl+Alt+Right") == "Strg+Alt+Rechts");
    ampify::i18n::SetLanguage("fr");
    CHECK(ampify::ShownShortcut("Shift+Win+K") == "Maj+Win+K");
}

TEST_CASE(Shortcut_ADefaultIsAShortcutInItsNormalFormOrEmpty) {
    CHECK(ErrorsOfDefault(R"("Ctrl+Alt+Right")").empty());
    CHECK(ErrorsOfDefault(R"("")").empty());
    for (const char* wrong : {R"("ctrl+alt+right")", R"("Right")", R"("Ctrl+Plus")", "true", "3"}) {
        CHECK(!ErrorsOfDefault(wrong).empty());
    }
}

TEST_CASE(Shortcut_AStoredValueThatIsNoShortcutReadsAsTheDefault) {
    const ampify::SettingSpec spec = Shortcut("Ctrl+Alt+Right");
    CHECK(ampify::SettingValue(spec, std::nullopt) == "Ctrl+Alt+Right");
    CHECK(ampify::SettingValue(spec, "alt+k") == "Alt+K");
    CHECK(ampify::SettingValue(spec, "") == "");  // turned off, not back to the default
    CHECK(ampify::SettingValue(spec, "Right") == "Ctrl+Alt+Right");
    CHECK(ampify::SettingProblem(spec, "Ctrl+Plus") == "unknown key: Plus");
}

TEST_CASE(Shortcut_ASettingsFileCarriesTheKeys) {
    namespace panel = ampify::settings_panel;
    const std::vector<ampify::SettingSpec> settings = {Shortcut("Ctrl+Alt+Right")};
    for (const char* value : {"Alt+K", ""}) {
        const std::string file = panel::ExportSettings("extension", "demo", settings, {{"skip", value}});
        panel::ImportRefusal refusal;
        auto read = panel::ImportSettings(file, "extension", "demo", settings, refusal);
        REQUIRE(read.has_value());
        CHECK(read->at("skip") == value);
    }
}
