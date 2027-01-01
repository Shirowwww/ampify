// A playlist on its way in: its songs show as they are found.
import * as imports from "../lib/imports.js";
import { Choose } from "./choose.js";
import { Actions, FollowSwitch, PAGE_PADDING, PlaylistHead, TrackRow, creditOf, serviceName, useChanges, usePages } from "./parts.js";
import { openPlaylist } from "./routes.js";
import { listed, n, t } from "./texts.js";

const { h, useState } = Ampify.React;
const { Button, ProgressBar, Text } = Ampify.components;
const ROWS = 30;

export const isFinding = ({ state }) => state === "reading" || state === "searching";

export function stateOf(job) {
  const { done, total } = imports.progressOf(job);
  if (job.state === "failed") return t(job.failed === "apple" ? "failed_make" : "failed_" + job.failed);
  if (job.state === "reading") return t("reading");
  if (job.state === "searching") return t("searching", { done, total });
  if (job.state === "making") return t("making");
  if (job.state === "done") return t("done");
  return listed(n("found", job.songs.size), job.choices.size > 0 ? n("toCheck", job.choices.size) : "");
}

export function MakeButton({ job }) {
  if (job.state === "done") return h(Button, { label: t("open"), variant: "primary", onClick: () => openPlaylist(job.uid) });
  const waiting = job.wanted && isFinding(job);
  const label = waiting ? t("makeLater") : job.state === "making" ? t("making") : t("make");
  const nothing = job.state === "ready" && job.songs.size === 0;
  return h(Button, { label, variant: "primary", disabled: job.wanted || nothing || job.state === "failed", onClick: () => imports.make(job.id) });
}

function rowOf(job, key, order, onChoose) {
  const track = job.tracks.get(key);
  const song = job.songs.get(key);
  const asked = job.choices.has(key);
  const unsure = asked && job.choices.get(key).length > 0;
  const side = song ? song.album : unsure ? t("unsure") : asked ? t("notFound") : job.aside.has(key) ? t("leftOut") : "";
  return h(TrackRow, {
    key: `${order}`, cover: song?.artwork, title: track?.title || t("notFound"), line: track ? track.artists.join(", ") : "", side, accent: unsure,
    faint: !song && !asked, time: song?.durationMs || track?.ms, onChoose: onChoose && (() => onChoose(key)),
  });
}

export function JobPage({ job }) {
  useChanges();
  const { from, to, bar } = usePages(job.keys.length, ROWS);
  const { done, total } = imports.progressOf(job);
  const [asked, setAsked] = useState("");
  const [next] = job.choices.keys();
  const key = job.choices.has(asked) || job.aside.has(asked) ? asked : next;
  const open = job.state !== "done" && job.state !== "making";
  const canChoose = (item) => open && item !== key && (job.choices.has(item) || job.aside.has(item));
  const follows = job.service !== "file" && job.state !== "done" && job.state !== "failed";
  const facts = listed(serviceName(job.service), job.keys.length > 0 ? n("songs", job.keys.length) : "", job.skipped > 0 ? n("skipped", job.skipped) : "");
  return h("stack", { gap: 26, padding: PAGE_PADDING },
    h(PlaylistHead, { cover: job.cover, name: job.name, line: facts },
      h(Text, { size: 14 }, stateOf(job)),
      isFinding(job) ? h("row", null, h("stack", { width: 320 }, h(ProgressBar, total > 0 ? { value: done, max: total, label: t("searching", { done, total }) } : { label: t("reading") })), h("stack", { grow: true })) : null,
      job.waitMs > 0 ? h(Text, { variant: "caption" }, t("slow")) : null,
      h(Actions, null,
        h(MakeButton, { job }),
        job.state === "failed" ? h(Button, { label: t("again"), onClick: () => imports.again(job.id) }) : null,
        h(Button, { label: job.state === "done" ? t("close") : t("cancel"), disabled: job.state === "making", onClick: () => (imports.drop(job.id), Ampify.ui.navigate("/playlist-import")) }),
        follows ? h(FollowSwitch, { service: job.service, value: job.follow, onChange: (on) => imports.follow(job.id, on) }) : null),
      job.state === "done" || job.state === "failed" ? null : h(Text, { variant: "caption", wrap: true }, t("library"))),
    open && key !== undefined ? h(Choose, {
      id: key, track: job.tracks.get(key), choices: job.choices.get(key) || job.aside.get(key), place: job.choices.size > 1 ? n("toCheck", job.choices.size) : "",
      onChoose: (song) => (setAsked(""), imports.choose(job.id, key, song)),
    }) : null,
    job.keys.length > 0 ? h("stack", null, ...job.keys.slice(from, to).map((item, at) => rowOf(job, item, from + at, canChoose(item) ? setAsked : null)), bar) : null);
}
