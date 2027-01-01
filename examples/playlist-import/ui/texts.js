// The texts of the app. Counted ones hold a form for each plural of their language, apart by "|".
import de from "./languages/de.js";
import en from "./languages/en.js";
import es from "./languages/es.js";
import fr from "./languages/fr.js";
import it from "./languages/it.js";
import ja from "./languages/ja.js";
import ko from "./languages/ko.js";
import pt from "./languages/pt.js";
import ru from "./languages/ru.js";
import zh from "./languages/zh.js";

Ampify.i18n.define({ en, fr, de, es, pt, ru, ja, zh, it, ko });

export const t = (key, values) => Ampify.i18n.t(key, values);

const ONE_FORM = ["ja", "zh", "ko"];
function formOf(count) {
  const { language } = Ampify.i18n;
  if (ONE_FORM.includes(language)) return 0;
  if (language === "ru") {
    const [tens, ones] = [Math.floor(count / 10) % 10, count % 10];
    return tens !== 1 && ones === 1 ? 0 : tens !== 1 && ones >= 2 && ones <= 4 ? 1 : 2;
  }
  return count === 1 || (language === "fr" && count === 0) ? 0 : 1;
}

// n("songs", 3) → "3 songs".
export function n(key, count) {
  const forms = t(key).split("|");
  return (forms[formOf(count)] || forms[forms.length - 1]).replace("{n}", Ampify.i18n.number(count));
}

export const listed = (...parts) => parts.filter(Boolean).join(" · ");

export function when(time) {
  const today = new Date().toDateString() === new Date(time).toDateString();
  return today ? t("today", { time: Ampify.i18n.time(time) }) : Ampify.i18n.date(time);
}

export function length(ms) {
  const seconds = Math.round((ms || 0) / 1000);
  return seconds > 0 ? `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}` : "";
}
