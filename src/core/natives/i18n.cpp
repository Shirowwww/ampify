// Natives of the module i18n (src/core/prelude/i18n.cpp): the display language and Ampify's own texts. No permission.

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/i18n.hpp"
#include "../base/locale_format.hpp"

namespace ampify::natives {

namespace {

struct I18nNatives : ScriptBridge {
    // native.i18nKit(key): the English text of `key` in Ampify's own texts, or undefined when there is no such text.
    AMPIFY_NATIVE(KitText) {
        std::string key = String(ctx, argc, argv, 0).value_or("");
        std::optional<std::string_view> found = i18n::Lookup(i18n::KitMessages(), key);
        if (!found) return JS_UNDEFINED;
        return JS_NewStringLen(ctx, found->data(), found->size());
    }

    // native.i18nKitShown(key): the same text in the display language, for the defaults of Ampify's components.
    AMPIFY_NATIVE(KitTextShown) {
        std::string shown = i18n::Text(String(ctx, argc, argv, 0).value_or(""));
        return JS_NewStringLen(ctx, shown.data(), shown.size());
    }

    // native.i18nDate(year, month, day): the day as the display locale writes it, "" for a day that does not exist.
    AMPIFY_NATIVE(DateShown) {
        auto part = [&](int index) { return static_cast<int>(Number(ctx, argc, argv, index)); };
        std::string shown = i18n::DateText(HostOf(Owner(ctx)).Locale(), part(0), part(1), part(2));
        return JS_NewStringLen(ctx, shown.data(), shown.size());
    }

    // native.i18nTime(hour, minute): the time of day as this PC's clock writes it.
    AMPIFY_NATIVE(TimeShown) {
        auto part = [&](int index) { return static_cast<int>(Number(ctx, argc, argv, index)); };
        std::string shown = i18n::TimeText("", part(0), part(1));
        return JS_NewStringLen(ctx, shown.data(), shown.size());
    }
};

}  // namespace

void DefineI18n(api::NativeScope& scope) {
    scope.Function("i18nKit", I18nNatives::KitText, 1);
    scope.Function("i18nKitShown", I18nNatives::KitTextShown, 1);
    scope.Function("i18nDate", I18nNatives::DateShown, 3);
    scope.Function("i18nTime", I18nNatives::TimeShown, 2);
    const std::string locale = ScriptBridge::HostOf(&scope.extension()).Locale();
    const i18n::NumberMarks marks = i18n::NumberMarksOf(locale);
    scope.String("i18nLanguage", i18n::LanguageCode(locale));
    scope.String("i18nGroup", marks.group);
    scope.String("i18nDecimal", marks.decimal);
}

}  // namespace ampify::natives
