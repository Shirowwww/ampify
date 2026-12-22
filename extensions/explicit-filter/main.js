// Explicit or clean: plays one version of the songs Apple has in both, explicit or clean, and skips the other one when
// it comes up (a clean version added by mistake, or the reverse). Songs Apple marks neither way always play. A song
// skipped once plays if the user goes back to it. A clean album has nothing else to play: after a few skips in a row
// its songs play, instead of the queue running to its end and through the songs Apple adds after it.

Ampify.i18n.define({
  en: { title: "Explicit or clean", skipped: "Skipped the {rating} version of \"{song}\"", only: "Only {rating} versions here, so they play", explicit: "explicit", clean: "clean" },
  fr: { title: "Explicite ou censuré", skipped: "Version {rating} de « {song} » passée", only: "Il n’y a que des versions {rating}s ici : elles se jouent", explicit: "explicite", clean: "censurée" },
  de: { title: "Explizit oder bereinigt", skipped: "Die {rating} Version von „{song}“ übersprungen", only: "Hier gibt es nur {rating} Versionen, sie werden gespielt", explicit: "explizite", clean: "bereinigte" },
  es: { title: "Explícita o limpia", skipped: "Se saltó la versión {rating} de «{song}»", only: "Aquí solo hay versiones de tipo {rating}: se reproducen", explicit: "explícita", clean: "limpia" },
  pt: { title: "Explícita ou limpa", skipped: "A versão {rating} de “{song}” foi pulada", only: "Aqui só há versões do tipo {rating}: elas tocam", explicit: "explícita", clean: "limpa" },
  ru: { title: "Откровенная или цензурная", skipped: "Пропущена {rating} версия «{song}»", only: "Здесь есть только такие версии ({rating}), они играют", explicit: "откровенная", clean: "цензурная" },
  ja: { title: "Explicit かクリーンか", skipped: "「{song}」の{rating}版をスキップしました", only: "ここには{rating}版しかないため、そのまま再生します", explicit: "Explicit", clean: "クリーン" },
  zh: { title: "露骨版或洁净版", skipped: "已跳过《{song}》的{rating}版", only: "这里只有{rating}版，因此照常播放", explicit: "露骨", clean: "洁净" },
  it: { title: "Esplicita o pulita", skipped: "Saltata la versione {rating} di «{song}»", only: "Qui ci sono solo versioni di tipo {rating}: vengono riprodotte", explicit: "esplicita", clean: "pulita" },
  ko: { title: "Explicit 또는 클린", skipped: "\"{song}\"의 {rating} 버전을 건너뛰었습니다", only: "여기에는 {rating} 버전만 있어 그대로 재생합니다", explicit: "Explicit", clean: "클린" },
});
const t = (key, values) => Ampify.i18n.t(key, values);

// The setting says which version to keep; the other rating is the one skipped.
const keep = () => (Ampify.config.get("keep") === "Clean" ? "clean" : "explicit");
const unwanted = () => (keep() === "clean" ? "explicit" : "clean");

const skippedEntries = new Set();  // queue entries skipped once: going back to one plays it
let lastSeen = "";
const SKIPS_IN_A_ROW = 3;
const PLAYED_MS = 5000;
let skipsInARow = 0;  // since a song that is not of the unwanted version played
let unratedSince = 0;

function follow(state) {
  const track = state && state.track;
  if (!track) return;
  const entry = track.queueItemId || track.id;
  // The rating is part of the key: when it comes after the song, the same entry is looked at again.
  const seen = entry + "|" + (track.contentRating || "");
  if (seen === lastSeen) return;
  lastSeen = seen;
  if (track.contentRating !== unwanted()) {
    // Apple may give the rating a moment after the song: one without any counts once it has played a little.
    if (track.contentRating) skipsInARow = 0;
    unratedSince = track.contentRating ? 0 : Date.now();
    return;
  }
  if (unratedSince && Date.now() - unratedSince > PLAYED_MS) skipsInARow = 0;
  unratedSince = 0;
  if (skippedEntries.has(entry) || skipsInARow > SKIPS_IN_A_ROW) return;
  skipsInARow += 1;
  const stays = skipsInARow > SKIPS_IN_A_ROW;
  if (!stays) skippedEntries.add(entry);
  const message = t(stays ? "only" : "skipped", { rating: t(track.contentRating), song: track.title });
  Ampify.log(message);
  Ampify.notify({ title: t("title"), text: message });
  if (!stays) Ampify.player.next();
}

follow(Ampify.player.state());
Ampify.player.on("trackchange", follow);
// Apple says the rating with the song, but a song restored at start may come before it: a state change brings it.
Ampify.player.on("statechange", follow);
