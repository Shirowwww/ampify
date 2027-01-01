// Spotify follows: while it is on, the Spotify app of this PC plays the song Apple Music plays, without sound. Off until the
// user has read what it means for their Spotify account. follower.js does it, match.js tells a song from another.
import { follower } from "./follower.js";
import { t } from "./texts.js";

const { h, useEffect, useState } = Ampify.React;
const { Button, Text } = Ampify.components;
const POPUP = "spotify-follow";
const LINK = "\uE71B";  // in Segoe Fluent Icons
const WIDTH = 340;

let redraw = null;  // the open popup's
const spotify = follower(() => show());

function show() {
  const on = spotify.phase() !== "off";
  Ampify.ui.setActive(button, on);
  Ampify.ui.setLabel(button, on ? `${t("title")} · ${t(spotify.phase())}` : t("title"));
  redraw?.();
}

function turn(on) {
  Ampify.storage.set("on", on);
  spotify.turn(on);
}

const Line = ({ children, ...look }) => h(Text, { size: 14, wrap: true, ...look }, children);

function Popup() {
  const [, setCount] = useState(0);
  useEffect(() => {
    redraw = () => setCount((count) => count + 1);
    return () => { redraw = null; };
  }, []);
  const phase = spotify.phase();
  if (phase === "off") {
    return h("stack", { gap: 12, width: WIDTH }, h(Line, null, t("what")), h(Line, { opacity: 0.7 }, t("warning")),
      h(Button, { label: t("on"), variant: "primary", onClick: () => turn(true) }));
  }
  return h("stack", { gap: 12, width: WIDTH }, h(Line, null, t(phase)),
    h("row", { gap: 8 },
      phase === "yours" ? h(Button, { label: t("again"), variant: "primary", onClick: spotify.takeBack }) : null,
      h(Button, { label: t("off"), onClick: () => turn(false) }), h("stack", { grow: true })));
}

const root = Ampify.ReactDOM.createRoot("popup:" + POPUP);
const button = Ampify.ui.playbar.addButton({ label: t("title"), icon: LINK, active: false, onClick: () => root.render(h(Popup)) });
if (Ampify.storage.get("on", false)) spotify.turn(true, false);
Ampify.onStop(() => root.unmount());
