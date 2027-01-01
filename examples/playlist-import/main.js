// Import playlists: a playlist of Spotify, Deezer or YouTube Music, or one in a file, made again in Apple Music with the same
// name, cover and order, and kept up to date. No account and no other program: the services' public pages are read from here,
// and Apple Music's own engine makes the playlist (Ampify.playlists).
//
// sources/ reads the services and the files. lib/match.js says whether a song is the one of a track, lib/find.js looks for it,
// lib/plan.js works out what to change, lib/follow.js does it. ui/ holds the pages.
import { keepFollowing } from "./lib/follow.js";
import { Home, ShownJob, ShownList } from "./ui/home.js";
import { HOME, JOB, LIST } from "./ui/routes.js";
import { t } from "./ui/texts.js";

const { h } = Ampify.React;
// The lines of a playlist, and an arrow into it.
const ICON = '<svg viewBox="0 0 24 24"><path d="M3 5h13v2H3zM3 10.5h9v2H3zM3 16h7v2H3zM17 9h2v7.17l2.29-2.3 1.42 1.42L18 20l-4.71-4.71 1.42-1.42L17 16.17z"/></svg>';

Ampify.ReactDOM.render(h(Home), "page:" + HOME);
Ampify.ReactDOM.render(h(ShownJob), "page:" + JOB);
Ampify.ReactDOM.render(h(ShownList), "page:" + LIST);
Ampify.ui.sidebar.addItem({ label: t("title"), icon: ICON, onClick: () => Ampify.ui.navigate(HOME) });
Ampify.onStop(keepFollowing());
