// The first page: a link or a file to import, what is on its way, and the playlists made so far.
import * as imports from "../lib/imports.js";
import * as lists from "../lib/lists.js";
import { isLink } from "../sources/index.js";
import { JobPage, MakeButton, isFinding, stateOf as stateOfJob } from "./job.js";
import { ListPage, stateOf } from "./list.js";
import { Cover, FollowSwitch, Heading, PAGE_PADDING, serviceName, useChanges, usePages } from "./parts.js";
import { showJob, showList, shown } from "./routes.js";
import { listed, n, t } from "./texts.js";

const { h, useState } = Ampify.React;
const { Button, Card, Text, TextField } = Ampify.components;
const ROWS = 10;  // of each list: a page holds 400 nodes at most
const COVER_SIDE = 56;

function Row({ cover, name, line, state, act, onClick, children }) {
  return h("row", { gap: 12, valign: "center" },
    h(Card, { grow: true, padding: 8, background: "#00000000", onClick, tooltip: listed(name, state) },
      h("row", { gap: 14 },
        h(Cover, { src: cover, side: COVER_SIDE }),
        h("stack", { grow: true, valign: "center" },
          h(Text, { size: 15, weight: 600, maxLines: 1 }, name || " "),
          h(Text, { variant: "caption", maxLines: 1 }, line)),
        h("stack", { grow: true, valign: "center" },
          h(Text, { size: 13, maxLines: 2, align: "right", ...(act ? { color: "accent", weight: 600 } : { opacity: 0.7 }) }, state)))),
    children);
}

function Jobs() {
  const jobs = imports.all().filter(({ state }) => state !== "done");
  const { from, to, bar } = usePages(jobs.length, ROWS);
  if (jobs.length === 0) return null;
  const open = jobs.filter((job) => !job.wanted && (isFinding(job) || job.state === "ready"));
  return h("stack", { gap: 2 },
    h("row", { gap: 12, padding: "0,0,8,0" }, h("stack", { grow: true, valign: "center" }, h(Heading, null, t("importing"))),
      open.length > 1 ? h(Button, { label: t("makeAll"), onClick: () => open.forEach(({ id }) => imports.make(id)) }) : null),
    ...jobs.slice(from, to).map((job) => h(Row, {
      key: job.id, cover: job.cover || job.songs.get(job.keys[0])?.artwork, name: job.name, line: listed(serviceName(job.service), job.keys.length > 0 ? n("songs", job.keys.length) : ""),
      state: stateOfJob(job), act: job.state === "ready" && job.choices.size > 0, onClick: () => showJob(job),
    }, h(MakeButton, { job }))), bar);
}

function Lists() {
  const all = lists.all().filter(({ playlist }) => playlist);
  const { from, to, bar } = usePages(all.length, ROWS);
  if (all.length === 0) return null;
  return h("stack", { gap: 2 },
    h("stack", { padding: "0,0,8,0" }, h(Heading, null, t("lists"))),
    ...all.slice(from, to).map((list) => {
      const { text, act } = stateOf(list);
      return h(Row, {
        key: list.uid, cover: list.cover, name: list.name, line: listed(serviceName(list.service), n("songs", list.count)), state: text, act, onClick: () => showList(list.uid),
      }, list.service === "file" || list.gone ? null : h(FollowSwitch, { service: list.service, value: Boolean(list.follow), onChange: (on) => lists.save(list.uid, { follow: on }) }));
    }), bar);
}

export function Home() {
  useChanges();
  const [link, setLink] = useState("");
  const [failed, setFailed] = useState("");
  const [busy, setBusy] = useState(false);
  const begin = async (text) => {
    if (busy || !text.trim()) return;
    setBusy(true);
    setFailed("");
    const { job, uid, failed: why } = await imports.fromLink(text);
    setBusy(false);
    setFailed(why || "");
    if (why) return;
    setLink("");
    if (job) showJob(job);
    else showList(uid);
  };
  const typed = (text) => {
    const pasted = text.length - link.length > 8;
    setLink(text);
    if (pasted && isLink(text)) begin(text);  // a pasted link needs no button
  };
  const openFile = async () => {
    setFailed("");
    const { jobs, failed: why } = await imports.fromFile();
    setFailed(why || "");
    if (jobs.length === 1) showJob(jobs[0]);
  };
  return h("stack", { gap: 34, padding: PAGE_PADDING },
    h("stack", { gap: 12 },
      h("row", { gap: 10 },
        h("stack", { grow: true }, h(TextField, { placeholder: t("paste"), value: link, onChange: typed })),
        h(Button, { label: t("import"), variant: "primary", disabled: busy || !link.trim(), onClick: () => begin(link) })),
      h("row", { gap: 12 },
        h(Text, { size: 14, valign: "center", opacity: 0.7, wrap: false }, t("private")),
        h(Button, { label: t("file"), tooltip: t("fileTip"), onClick: openFile }),
        h("stack", { grow: true })),
      failed ? h(Text, { size: 14, wrap: true, color: "accent" }, t("failed_" + failed)) : null),
    h(Jobs), h(Lists));
}

export function ShownJob() {
  useChanges();
  return shown.job ? h(JobPage, { key: shown.job.id, job: shown.job }) : h(Home);
}

export function ShownList() {
  useChanges();
  return shown.uid ? h(ListPage, { key: shown.uid, uid: shown.uid }) : h(Home);
}
