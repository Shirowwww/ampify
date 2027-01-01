// The page of a playlist this app made: whether it is up to date, what changed, and what Apple Music did not have.
import * as follow from "../lib/follow.js";
import * as imports from "../lib/imports.js";
import * as lists from "../lib/lists.js";
import { services } from "../sources/index.js";
import { Choose } from "./choose.js";
import { Actions, FollowSwitch, Heading, PAGE_PADDING, PlaylistHead, SOFT, TrackRow, serviceName, useChanges, usePages } from "./parts.js";
import { HOME, openPlaylist, showJob } from "./routes.js";
import { listed, n, t, when } from "./texts.js";

const { h, useState } = Ampify.React;
const { Button, Text } = Ampify.components;
const ROWS = 20;
const MOST_CHANGES = 8;
const TITLES = 3;
const WHEN_WIDTH = 130;

export function stateOf(list) {
  if (follow.isBusy(list.uid)) return { text: t("checking") };
  if (list.gone) return { text: t("gone"), act: true };
  if (list.hold) return { text: t("holdShort"), act: true };
  if (list.failed) return { text: t("failed_" + list.failed) };
  if (list.missing > 0) return { text: n("toCheck", list.missing), act: true };
  const { last } = list;
  if (last && !last.first && last.added + last.removed > 0) {
    return { text: listed(last.added ? n("added", last.added) : "", last.removed ? n("removed", last.removed) : "", when(last.at)) };
  }
  return { text: list.follow ? t("upToDate") : n("songs", list.count) };
}

function Ask({ text, children }) {
  return h("stack", { gap: 12, padding: 18, background: SOFT, cornerRadius: 10 }, h(Text, { size: 15, wrap: true }, text), h(Actions, null, ...children));
}

async function makeAgain({ uid, service, source }) {
  lists.forget(uid);
  const { job } = await imports.fromLink(services[service].link(source));
  if (job) showJob(job);
  else Ampify.ui.navigate(HOME);
}

function forget(uid) {
  lists.forget(uid);
  Ampify.ui.navigate(HOME);
}

function Question({ list }) {
  const { uid } = list;
  if (list.gone) {
    return h(Ask, { text: t("goneMore") },
      services[list.service] ? h(Button, { label: t("makeAgain"), variant: "primary", onClick: () => makeAgain(list) }) : null,
      h(Button, { label: t("forget"), onClick: () => forget(uid) }));
  }
  if (!list.hold) return null;
  return h(Ask, { text: n("hold", list.hold) },
    h(Button, { label: t("holdYes"), variant: "primary", onClick: () => follow.check(uid, { sure: true, byUser: true }) }),
    h(Button, { label: t("holdNo"), onClick: () => lists.save(uid, { hold: 0, follow: false, open: false }) }));
}

const named = ({ count, titles }) => listed(titles.slice(0, TITLES).join(", "), count > TITLES ? n("more", count - TITLES) : "");

function Change({ entry }) {
  const { at, first, added, removed, moved } = entry;
  const lines = first ? [[t("made", { songs: n("songs", added.count) }), ""]] : [
    added.count > 0 ? [n("added", added.count), named(added)] : null,
    removed.count > 0 ? [n("removed", removed.count), named(removed)] : null,
    moved && added.count + removed.count === 0 ? [t("moved"), ""] : null,
  ].filter(Boolean);
  return h("row", { gap: 16, padding: "8,0,8,0" },
    h("stack", { width: WHEN_WIDTH, padding: "2,0,0,0" }, h(Text, { variant: "caption" }, when(at))),
    h("stack", { grow: true, gap: 2 }, ...lines.map(([what, titles]) => h(Text, { size: 14, maxLines: 2 }, listed(what, titles)))));
}

function Missing({ list, missing, chosen, onChoose }) {
  const entries = Object.entries(missing);
  const { from, to, bar } = usePages(entries.length, ROWS);
  return h("stack", { gap: 8 },
    h(Heading, null, t("missing")),
    h("stack", null, ...entries.slice(from, to).map(([key, track]) => h(TrackRow, {
      key, title: track.title, line: track.artists.join(", "), accent: !track.aside && track.choices?.length > 0, faint: Boolean(track.aside),
      side: track.aside ? t("leftOut") : track.refused ? t("refused") : track.choices?.length > 0 ? t("unsure") : t("notFound"),
      busy: key === chosen || follow.isBusy(list.uid), onChoose: () => onChoose(key),
    })), bar));
}

export function ListPage({ uid }) {
  useChanges();
  const [asked, setAsked] = useState("");
  const list = lists.get(uid);
  if (!list) return h(Text, { size: 14 }, t("gone"));
  const { missing, log } = lists.bodyOf(uid);
  const busy = follow.isBusy(uid);
  const [first] = Object.keys(missing).filter((key) => missing[key].choices?.length > 0 && !missing[key].aside);
  const key = missing[asked] ? asked : first;
  const facts = listed(serviceName(list.service), n("songs", list.count));
  const checked = list.checkedAt && services[list.service] ? t("checked", { when: when(list.checkedAt) }) : "";
  return h("stack", { gap: 30, padding: PAGE_PADDING },
    h(PlaylistHead, { cover: list.cover, name: list.name, line: facts },
      h(Text, { size: 14, maxLines: 2, tooltip: checked }, listed(stateOf(list).text, busy || list.failed ? "" : checked)),
      h(Actions, null,
        h(Button, { label: t("open"), variant: "primary", disabled: Boolean(list.gone), onClick: () => openPlaylist(uid) }),
        list.gone ? null : h(Button, { label: t("checkNow"), disabled: busy, onClick: () => follow.check(uid, { byUser: true }) }),
        h(Button, { label: t("forget"), tooltip: t("forgetTip"), disabled: busy, onClick: () => forget(uid) }),
        services[list.service] && !list.gone ? h(FollowSwitch, { service: list.service, value: Boolean(list.follow), onChange: (on) => lists.save(uid, { follow: on }) }) : null)),
    h(Question, { list }),
    key && !busy ? h(Choose, { id: key, track: missing[key], choices: missing[key].choices || [], onChoose: (song) => (setAsked(""), follow.choose(uid, key, song)) }) : null,
    log.length > 0 ? h("stack", { gap: 8 }, h(Heading, null, t("changes")), h("stack", null, ...log.slice(0, MOST_CHANGES).map((entry) => h(Change, { key: String(entry.at), entry })))) : null,
    Object.keys(missing).length > 0 ? h(Missing, { list, missing, chosen: key, onChoose: setAsked }) : null);
}
