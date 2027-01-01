// One track Apple Music has no sure match for, and what may be it: a song of the list, one the user searches for, or none.
import { choiceOf } from "../lib/follow.js";
import { searchFor } from "../lib/find.js";
import { plainTitle } from "../lib/match.js";
import { Cover, SOFT, creditOf } from "./parts.js";
import { length, listed, t } from "./texts.js";

const { h, useEffect, useState } = Ampify.React;
const { Button, Card, Text, TextField } = Ampify.components;

const NAMED = ["clean", "live", "karaoke", "remix"];  // the reasons worth a word

function Choice({ song, order, onClick }) {
  const why = NAMED.includes(song.why) ? t("why_" + song.why) : "";
  return h(Card, { padding: 8, onClick, tooltip: listed(song.title, song.artist, song.album), enter: `rise 250ms ${order * 30}ms` },
    h("row", { gap: 12 },
      h(Cover, { src: song.artwork, side: 52, radius: 5 }),
      h("stack", { grow: true, valign: "center" },
        h(Text, { size: 14, weight: 600, maxLines: 1 }, song.title),
        h(Text, { variant: "caption", maxLines: 1 }, song.artist),
        h(Text, { variant: "caption", maxLines: 1, ...(why ? { color: "accent" } : {}) }, listed(why || song.album, length(song.durationMs))))));
}

// id: what sets the track apart. track: { title, artists, album, ms }, another object at each drawing. onChoose(song), null to leave it out.
export function Choose({ id, track, choices, place, onChoose }) {
  const [typed, setTyped] = useState("");
  const [found, setFound] = useState(null);  // null before a search, "busy" during one
  useEffect(() => {
    setTyped([plainTitle(track.title), track.artists[0]].filter(Boolean).join(" "));
    setFound(null);
  }, [id]);
  const search = async () => {
    setFound("busy");
    try {
      setFound((await searchFor(typed)).map(choiceOf));
    } catch (error) {
      Ampify.log("search: " + error.message);
      setFound([]);
    }
  };
  const shown = Array.isArray(found) ? found : choices;
  const note = found === "busy" ? t("checking") : shown.length > 0 ? t("check") : found ? t("searchNone") : t("checkNone");
  return h("stack", { gap: 12, padding: 18, background: SOFT, cornerRadius: 10, enter: "rise 300ms" },
    h("row", { gap: 12 },
      h("stack", { grow: true },
        h(Text, { size: 16, weight: 600, maxLines: 1 }, track.title),
        h(Text, { variant: "caption", maxLines: 1 }, listed(creditOf(track), length(track.ms)))),
      place ? h(Text, { variant: "caption", valign: "start" }, place) : null),
    h(Text, { size: 14 }, note),
    shown.length > 0 ? h("grid", { columns: 3, minColumn: 260, gap: 10 },
      ...shown.map((song, order) => h(Choice, { key: song.id, song, order, onClick: () => onChoose(song) }))) : null,
    h("row", { gap: 10 },
      h("stack", { grow: true }, h(TextField, { placeholder: t("search"), value: typed, onChange: setTyped })),
      h(Button, { label: t("search"), disabled: !typed.trim() || found === "busy", onClick: search }),
      h(Button, { label: t("aside"), onClick: () => onChoose(null) })));
}
