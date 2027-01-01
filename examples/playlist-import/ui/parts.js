// What the pages of the app share.
import { services } from "../sources/index.js";
import * as lists from "../lib/lists.js";
import { length, listed, t } from "./texts.js";

const { h, useEffect, useState } = Ampify.React;
const { Button, Text, Toggle } = Ampify.components;

export const FAINT = "#2B808080";  // over a light page as over a dark one
export const SOFT = "#1A808080";
export const PAGE_PADDING = "0,8,40,0";
export const serviceName = (service) => services[service]?.name || t("fromFile");

// Draws the page again when a playlist or an import changes.
export function useChanges() {
  const [, setStamp] = useState(0);
  useEffect(() => lists.watch(() => setStamp((stamp) => stamp + 1)), []);
}

export function Cover({ src, side, radius = 6, enter }) {
  const look = { width: side, height: side, cornerRadius: radius };
  return src ? h("image", { src, label: "", fit: "cover", ...look, ...(enter ? { enter } : {}) }) : h("stack", { background: FAINT, ...look });
}

export const Heading = ({ children }) => h(Text, { size: 18, weight: 600 }, children);

export function FollowSwitch({ service, value, onChange }) {
  const tooltip = t("followTip", { service: serviceName(service) });
  return h("row", { gap: 10, valign: "center" },
    h(Toggle, { tooltip, value, onChange: (on) => onChange(Boolean(on)) }),
    h(Text, { size: 14, valign: "center", wrap: false }, t("follow")));
}

// The top of a playlist's page, as Apple Music has it: the cover, the name, what it is, then `children`.
const COVER_SIDE = 200;
export function PlaylistHead({ cover, name, line, children }) {
  return h("row", { gap: 28, enter: "rise 350ms" },
    h(Cover, { src: cover, side: COVER_SIDE, radius: 8 }),
    h("stack", { grow: true, gap: 6, valign: "end" },
      h(Text, { size: 30, weight: 700, maxLines: 2 }, name || " "),
      h(Text, { size: 14, maxLines: 1, opacity: 0.7 }, line || " "),
      ...[].concat(children)));
}

export const Actions = ({ children }) => h("row", { gap: 12, padding: "10,0,0,0" }, ...[].concat(children).filter(Boolean), h("stack", { grow: true }));

// A list cut in pages: the interface holds 400 nodes.
export function usePages(total, size) {
  const [page, setPage] = useState(0);
  const last = Math.max(0, Math.ceil(total / size) - 1);
  const at = Math.min(page, last);
  const from = at * size;
  const bar = total <= size ? null : h("row", { gap: 12, padding: "8,0,0,0" },
    h(Button, { label: t("newer"), disabled: at === 0, onClick: () => setPage(at - 1) }),
    h(Text, { variant: "caption", valign: "center" }, t("range", { from: from + 1, to: Math.min(total, from + size), total })),
    h(Button, { label: t("older"), disabled: at === last, onClick: () => setPage(at + 1) }),
    h("stack", { grow: true }));
  return { from, to: from + size, bar };
}

const ROW_COVER = 40;
const ROW_END = 104;  // the same for a length and for a button, so that the middle column stays in line
export function TrackRow({ cover, title, line, side, accent = false, faint = false, time, busy = false, onChoose }) {
  return h("row", { gap: 14, padding: "6,0,6,0", valign: "center" },
    h(Cover, { src: cover, side: ROW_COVER, radius: 4, enter: "fade 300ms" }),
    h("stack", { grow: true, valign: "center", opacity: faint ? 0.55 : 1 },
      h(Text, { size: 14, maxLines: 1 }, title),
      h(Text, { variant: "caption", maxLines: 1 }, line || " ")),
    h("stack", { grow: true, valign: "center" },
      h(Text, { size: 13, maxLines: 1, ...(accent ? { color: "accent", weight: 600 } : { opacity: 0.7 }) }, side || " ")),
    h("stack", { width: ROW_END, valign: "center" },
      onChoose ? h(Button, { label: t("choose"), align: "end", disabled: busy, onClick: onChoose }) : h(Text, { size: 13, align: "right", opacity: 0.7 }, length(time) || " ")));
}

export const creditOf = ({ artists = [], album = "" }) => listed(artists.join(", "), album);
