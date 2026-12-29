// Module i18n: Ampify.i18n, the texts of an element in several languages. Ampify.i18n.language is the Windows display
// language as two letters ("en", "fr"...), from the host locale; Ampify.locale stays the full app locale.
// Natives: src/core/natives/i18n.cpp.

namespace ampify::prelude {

extern const char kI18n[];
const char kI18n[] = R"AMPIFYJS(
  const i18nTables = new Map();
  const i18nLanguage = text(native.i18nLanguage) || "en";

  // "{name}" is replaced by vars.name. A placeholder without a value stays visible.
  const fillText = (pattern, vars) => {
    if (!vars || typeof vars !== "object") return pattern;
    return pattern.replace(/\{(\w+)\}/g, (whole, name) =>
      Object.prototype.hasOwnProperty.call(vars, name) ? text(vars[name]) : whole);
  };

  Ampify.i18n = {
    language: i18nLanguage,
    // define({ en: { key: "text" }, fr: { key: "texte" } }). May be called again: later texts replace earlier ones.
    define(messages) {
      if (!messages || typeof messages !== "object") throw new TypeError("i18n.define expects an object { en, fr, ... }");
      for (const language of Object.keys(messages)) {
        const table = messages[language];
        if (!table || typeof table !== "object") throw new TypeError("i18n.define: " + language + " must be an object");
        if (!i18nTables.has(language)) i18nTables.set(language, new Map());
        for (const key of Object.keys(table)) i18nTables.get(language).set(key, text(table[key]));
      }
    },
    // The text of `key` in the display language, then in English, then Ampify's own English texts ("kit.tray.next"),
    // then the key itself.
    t(key, vars) {
      const name = text(key);
      let pattern = i18nTables.get(i18nLanguage)?.get(name);
      if (pattern === undefined) pattern = i18nTables.get("en")?.get(name);
      if (pattern === undefined && name.startsWith("kit.")) pattern = native.i18nKit(name.slice(4));
      if (pattern === undefined) pattern = name;
      return fillText(pattern, vars);
    },
    // 11974.5 as "11 974,5" in French and "11,974.5" in English.
    number(value) {
      const plain = String(Number(value));
      const parts = /^(-?)(\d+)(?:\.(\d+))?$/.exec(plain);
      if (!parts) return plain;
      const whole = parts[2].replace(/\B(?=(\d{3})+$)/g, text(native.i18nGroup));
      return parts[1] + whole + (parts[3] ? text(native.i18nDecimal) + parts[3] : "");
    },
    // The day of a time in ms or of a Date, on this PC's clock: "25 d\u00e9c. 2026", "Dec 25, 2026". "" when there is none.
    date(time) {
      const day = new Date(time);
      return Number.isNaN(day.getTime()) ? "" : native.i18nDate(day.getFullYear(), day.getMonth() + 1, day.getDate());
    },
    // The time of day of the same: "14:05" or "2:05 PM", as Windows' clock shows it on this PC. "" when there is none.
    time(time) {
      const at = new Date(time);
      return Number.isNaN(at.getTime()) ? "" : native.i18nTime(at.getHours(), at.getMinutes());
    },
  };
)AMPIFYJS";

}  // namespace ampify::prelude
