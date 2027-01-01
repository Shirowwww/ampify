// The site's behaviours: copy buttons, the documentation's search, the theme the home page wears, smooth scrolling,
// reveal on scroll, and the Marketplace, which reads the public catalog and reads it again while the page stays open.
// Everything from the catalog is put in the page as text, never as HTML.
(() => {
  "use strict";

  const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)");
  // The newest catalog first, which lists every version; the older ones are the fallback while it is missing.
  const CATALOGS = [
    "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/catalog-1.5.json",
    "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/catalog-1.3.json",
    "https://raw.githubusercontent.com/Shirowwww/ampify-catalog/main/catalog.json",
  ];
  const KINDS = ["theme", "snippet", "extension", "app"];
  // Retired in 1.3 (src/core/theme/retired.cpp): the catalog still lists them for Ampify 1.2.1, Ampify hides them.
  const RETIRED = new Set([
    "animated-artwork", "bottom-playbar", "centred-lyrics", "compact-sidebar", "cover-ambience", "dark-lyrics",
    "ember", "focused-lyrics", "hide-buttons", "hide-explicit", "high-contrast", "hover-row-actions", "hover-search",
    "lyrics-spotlight", "playbar-times", "progress-mascot", "progress-thickness", "sidebar-icons", "square-corners",
  ]);
  // An entry is its first version; later ones are in `newer`, oldest first. The page shows the latest.
  const newestVersion = (item) => {
    const newer = Array.isArray(item.newer) ? item.newer.filter((v) => v && typeof v === "object") : [];
    return newer.length ? { ...item, ...newer[newer.length - 1], kind: item.kind, id: item.id } : item;
  };
  const REFRESH_MS = 5 * 60 * 1000;
  const ROTATE_MS = 5000;
  const COPIED_MS = 1600;
  const STAGGER_MS = 40;
  const STAGGER_MAX = 12;

  function el(tag, props = {}, children = []) {
    const node = document.createElement(tag);
    for (const [key, value] of Object.entries(props)) {
      if (value === undefined || value === null) continue;
      if (key === "text") node.textContent = value;
      else if (key === "class") node.className = value;
      else node.setAttribute(key, value);
    }
    for (const child of children) if (child) node.append(child);
    return node;
  }

  async function copyText(text) {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(text);
      return;
    }
    const area = el("textarea", { readonly: "", style: "position:fixed;opacity:0" });
    area.value = text;
    document.body.append(area);
    area.select();
    document.execCommand("copy");
    area.remove();
  }

  function wireCopy(button, getText) {
    const label = button.textContent;
    button.addEventListener("click", async (event) => {
      event.stopPropagation();
      try {
        await copyText(getText());
        button.textContent = button.dataset.done || label;
        button.classList.add("done");
        setTimeout(() => {
          button.textContent = label;
          button.classList.remove("done");
        }, COPIED_MS);
      } catch {
        button.textContent = label;
      }
    });
  }

  function initCopyButtons() {
    for (const button of document.querySelectorAll("button[data-copy]")) {
      const target = document.getElementById(button.dataset.copy);
      if (target) wireCopy(button, () => target.textContent.trim());
    }
  }

  // ---- Documentation -----------------------------------------------------------------------------------------------

  // Every code block gets a copy button, and every section heading a link to itself.
  function initDoc() {
    const { copy, copied } = document.body.dataset;
    for (const pre of document.querySelectorAll(".prose pre")) {
      const box = el("div", { class: "codebox" });
      pre.replaceWith(box);
      const button = el("button", { type: "button", class: "copy", "data-done": copied, text: copy });
      box.append(pre, button);
      wireCopy(button, () => pre.textContent.trimEnd());
    }
    for (const heading of document.querySelectorAll(".prose :is(h2, h3)[id]")) {
      heading.append(el("a", { class: "here", href: `#${heading.id}`, "aria-label": heading.textContent, text: "#" }));
    }
  }

  const plain = (text) => text.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "");

  /** The sections that hold every word asked for, the ones that name it in their title first. */
  function findSections(index, query) {
    const FOUND_MAX = 8;
    const words = plain(query).split(/\s+/).filter(Boolean);
    if (!words.length) return [];
    const score = ({ page, heading, text }) => words.reduce((sum, word) => {
      const points = (heading.startsWith(word) ? 9 : heading.includes(word) ? 6 : 0) + (page.includes(word) ? 3 : 0) + (text.includes(word) ? 1 : 0);
      return points ? sum + points : -Infinity;
    }, 0);
    return index.map((entry) => ({ entry, points: score(entry) })).filter(({ points }) => points > 0)
      .sort((a, b) => b.points - a.points).slice(0, FOUND_MAX).map(({ entry }) => entry);
  }

  // The words around the first match, with every match marked.
  function excerpt(text, words) {
    const BEFORE = 40;
    const LENGTH = 150;
    const low = plain(text);
    // Accents dropped from `low` would shift its places; the text is then shown from its start.
    const same = low.length === text.length;
    const first = same ? Math.min(...words.map((w) => low.indexOf(w)).filter((i) => i >= 0), Infinity) : 0;
    const from = Number.isFinite(first) && first > BEFORE ? text.indexOf(" ", first - BEFORE) + 1 : 0;
    const part = text.slice(from, from + LENGTH);
    const node = el("span", { text: from ? "… " : "" });
    let at = 0;
    while (same && at < part.length) {
      const next = words.map((w) => [low.slice(from, from + LENGTH).indexOf(w, at), w.length]).filter(([i]) => i >= 0).sort((a, b) => a[0] - b[0])[0];
      if (!next) break;
      node.append(part.slice(at, next[0]), el("mark", { text: part.slice(next[0], next[0] + next[1]) }));
      at = next[0] + next[1];
    }
    node.append(part.slice(at), from + LENGTH < text.length ? "…" : "");
    return node;
  }

  function initFind(form) {
    const input = form.querySelector("input");
    const list = form.querySelector(".found");
    let loading = null;
    let at = -1;
    const load = () => {
      loading = loading || fetch(form.dataset.find).then((r) => (r.ok ? r.json() : Promise.reject(new Error(String(r.status)))))
        .then((rows) => rows.map(([url, title, name, body]) => ({ url, title, name, body, page: plain(title), heading: plain(name), text: plain(body) })))
        .catch((error) => { loading = null; throw error; });
      return loading;
    };
    const point = (index) => {
      const links = [...list.querySelectorAll("a")];
      if (!links.length) return;
      at = (index + links.length) % links.length;
      links.forEach((link, i) => link.classList.toggle("at", i === at));
      links[at].scrollIntoView({ block: "nearest" });
    };
    const show = async () => {
      const query = input.value.trim();
      if (!query) { list.hidden = true; return; }
      let index;
      try { index = await load(); } catch { index = []; }
      if (input.value.trim() !== query) return;
      const words = plain(query).split(/\s+/).filter(Boolean);
      const rows = findSections(index, query).map(({ url, title, name, body }) => el("li", {}, [
        el("a", { href: url }, [el("strong", { text: name }), title === name ? null : el("small", { text: title }), excerpt(body, words)]),
      ]));
      list.replaceChildren(...(rows.length ? rows : [el("li", { class: "none", role: "status", text: form.dataset.none })]));
      list.hidden = false;
      at = -1;
      if (rows.length) point(0);
    };
    input.addEventListener("focus", () => { load().catch(() => {}); show(); });
    input.addEventListener("input", show);
    input.addEventListener("keydown", (event) => {
      if (event.key === "ArrowDown") point(at + 1);
      else if (event.key === "ArrowUp") point(at - 1);
      else if (event.key === "Escape") { list.hidden = true; input.blur(); } else return;
      event.preventDefault();
    });
    form.addEventListener("submit", (event) => {
      event.preventDefault();
      const link = list.querySelector("a.at");
      if (link && !list.hidden) { location.href = link.href; list.hidden = true; }
    });
    document.addEventListener("pointerdown", (event) => { if (!form.contains(event.target)) list.hidden = true; });
    form.addEventListener("focusout", (event) => { if (event.relatedTarget && !form.contains(event.relatedTarget)) list.hidden = true; });
    list.addEventListener("click", () => { list.hidden = true; });
    document.addEventListener("keydown", (event) => {
      const typing = event.target.closest && event.target.closest("input, textarea, select, [contenteditable]");
      const asked = (event.key === "/" && !typing && !event.ctrlKey && !event.altKey && !event.metaKey) || (event.key === "k" && (event.ctrlKey || event.metaKey));
      if (!asked) return;
      event.preventDefault();
      input.focus();
      input.select();
    });
  }

  // ---- Motion -----------------------------------------------------------------------------------------------------

  // Sections and cards rise into place once, the first time they come into view.
  const revealer = "IntersectionObserver" in window && !reducedMotion.matches
    ? new IntersectionObserver((entries) => {
      for (const entry of entries) {
        if (!entry.isIntersecting) continue;
        entry.target.classList.add("in");
        revealer.unobserve(entry.target);
      }
    }, { rootMargin: "0px 0px -8% 0px" })
    : null;

  function reveal(node, index = 0) {
    if (!revealer) return;
    node.classList.add("reveal");
    node.style.setProperty("--delay", `${Math.min(index, STAGGER_MAX) * STAGGER_MS}ms`);
    revealer.observe(node);
  }

  function initReveal() {
    document.querySelectorAll("[data-reveal]").forEach((node) => reveal(node));
    document.querySelectorAll("[data-reveal-children]").forEach((parent) => [...parent.children].forEach(reveal));
  }

  // The home page wears the theme its window shows. A click picks one for good; until then the next one comes alone, but
  // only while the window is in view, so the colours never change under someone reading further down.
  function initLooks(stage) {
    const images = [...stage.querySelectorAll(".window img[data-theme-id]")];
    const buttons = [...stage.querySelectorAll("button[data-look]")];
    const looks = buttons.map((button) => JSON.parse(button.dataset.look));
    const bar = document.querySelector('meta[name="theme-color"]');
    if (images.length < 2 || images.length !== looks.length) return;
    let current = 0;
    let timer = 0;
    let picked = false;
    let held = false;
    let inView = true;

    const wear = (look) => {
      const colours = {
        "--bg": look.bg, "--raise": look.raise, "--raise-2": look.raise2, "--raise-3": look.raise2, "--line": look.line,
        "--line-2": look.line2, "--ink": look.ink, "--muted": look.muted, "--accent": look.accent,
        "--accent-ink": look.over, "--corner": `${look.radius}px`,
      };
      for (const [name, value] of Object.entries(colours)) document.documentElement.style.setProperty(name, value);
      if (bar) bar.content = look.bg;
    };
    // The picture first: a page that changes colour around the old theme would look broken on a slow line.
    const show = async (index) => {
      const next = (index + images.length) % images.length;
      if (next === current) return;
      const before = current;
      current = next;
      images[next].loading = "eager";
      await images[next].decode().catch(() => {});
      if (current !== next) return;
      stage.querySelector(".window").classList.add("live");
      images.forEach((img, i) => {
        img.classList.toggle("on", i === next);
        img.classList.toggle("was", i === before);
      });
      buttons.forEach((button, i) => button.setAttribute("aria-pressed", String(i === next)));
      wear(looks[next]);
    };
    const start = () => {
      clearInterval(timer);
      const alone = !picked && !held && !stage.dataset.filming && inView && !reducedMotion.matches && !document.hidden;
      if (alone) timer = setInterval(() => show(current + 1), ROTATE_MS);
    };
    const hold = (value) => { held = value; start(); };

    buttons.forEach((button, i) => button.addEventListener("click", () => {
      picked = true;
      start();
      show(i);
    }));
    stage.addEventListener("pointerenter", () => hold(true));
    stage.addEventListener("pointerleave", () => hold(false));
    stage.addEventListener("focusin", () => hold(true));
    stage.addEventListener("focusout", () => hold(false));
    stage.addEventListener("film", start);
    document.addEventListener("visibilitychange", start);
    reducedMotion.addEventListener("change", start);
    if ("IntersectionObserver" in window) {
      new IntersectionObserver(([entry]) => { inView = entry.isIntersecting; start(); }, { threshold: 0.5 })
        .observe(stage.querySelector(".window"));
    }
    start();
  }

  // A silent loop plays while it is on screen; with less motion asked for, its picture stays.
  // The film takes the place of the theme shown, and gives it back at its end, on Close, Escape or a theme picked. It is
  // loaded only when asked for; without this script its link opens the file.
  function initFilm(link) {
    const stage = document.getElementById("film");
    const frame = stage && stage.querySelector(".window");
    if (!frame) return;
    let shown = null;
    const change = (filming) => {
      if (filming) stage.dataset.filming = "1";
      else delete stage.dataset.filming;
      stage.dispatchEvent(new Event("film"));
    };
    const close = () => {
      if (!shown) return;
      const { video, button } = shown;
      const focused = frame.contains(document.activeElement);
      shown = null;
      video.pause();
      video.remove();
      button.remove();
      change(false);
      if (focused) link.focus({ preventScroll: true });
    };
    const open = () => {
      stage.scrollIntoView({ behavior: reducedMotion.matches ? "auto" : "smooth", block: "start" });
      if (!shown) {
        const video = el("video", { src: link.href, poster: link.dataset.poster, controls: "", playsinline: "", "aria-label": link.textContent.trim() });
        const button = el("button", { type: "button", class: "film-close", "aria-label": link.dataset.close });
        button.addEventListener("click", close);
        video.addEventListener("ended", async () => {
          if (document.fullscreenElement === video) await document.exitFullscreen().catch(() => {});
          close();
        });
        frame.append(video, button);
        shown = { video, button };
        change(true);
      }
      shown.video.focus({ preventScroll: true });
      shown.video.play().catch(() => {});   // a page opened on #film has no click yet: the player waits, with its controls
    };
    link.addEventListener("click", (event) => {
      if (event.ctrlKey || event.metaKey || event.shiftKey) return;
      event.preventDefault();
      open();
    });
    stage.addEventListener("click", (event) => { if (event.target.closest("[data-look]")) close(); });
    document.addEventListener("keydown", (event) => { if (event.key === "Escape" && !document.fullscreenElement) close(); });
    if (location.hash === "#film") open();
  }

  function initLoop(video) {
    if (!("IntersectionObserver" in window)) return;
    let seen = false;
    const update = () => {
      if (seen && !reducedMotion.matches) video.play().catch(() => {});
      else video.pause();
    };
    new IntersectionObserver(([entry]) => { seen = entry.isIntersecting; update(); }, { threshold: 0.2 }).observe(video);
    reducedMotion.addEventListener("change", update);
  }

  function initSmoothScroll() {
    if (reducedMotion.matches || typeof window.Lenis !== "function") return null;
    const lenis = new window.Lenis({ lerp: 0.12, smoothWheel: true });
    const frame = (time) => {
      lenis.raf(time);
      requestAnimationFrame(frame);
    };
    requestAnimationFrame(frame);
    return lenis;
  }

  // In a guide's list of sections, marks the one being read: the last heading above the upper part of the window.
  function initSections() {
    const links = [...document.querySelectorAll(".on-page .toc a")];
    const headings = links.map((link) => document.getElementById(decodeURIComponent(link.hash.slice(1))));
    if (!links.length) return;
    const mark = () => {
      const line = window.innerHeight * 0.25;
      const atEnd = window.innerHeight + window.scrollY >= document.documentElement.scrollHeight - 4;
      const above = headings.filter((heading) => heading && heading.getBoundingClientRect().top < line).length;
      const current = atEnd ? links.length - 1 : above - 1;
      links.forEach((link, i) => {
        if (i !== current) return link.removeAttribute("aria-current");
        if (link.hasAttribute("aria-current")) return undefined;
        link.setAttribute("aria-current", "true");
        const list = link.closest(".on-page");
        const place = link.offsetTop - list.clientHeight / 2;
        if (list.scrollHeight > list.clientHeight) list.scrollTop = place;
        return undefined;
      });
    };
    window.addEventListener("scroll", mark, { passive: true });
    mark();
  }

  // The docs are written for GitHub, where they link to files outside docs/ (examples, credits). On the site
  // those links leave it: they go to the file on GitHub instead.
  function initRepoLinks() {
    const { base, repo } = document.body.dataset;
    if (!base || !repo) return;
    for (const link of document.querySelectorAll(".prose a[href]")) {
      const url = new URL(link.href, location.href);
      if (url.origin !== location.origin || url.pathname.startsWith(base)) continue;
      // The documentation index turns README.md's .md links into .html ones; outside docs/ only the .md exists.
      const path = url.pathname.replace(/^\/+/, "").replace(/\.html$/, ".md");
      const isFile = /\.[a-z0-9]+$/i.test(path);
      link.href = `${repo}/${isFile ? "blob" : "tree"}/main/${path.replace(/\/$/, "")}${url.hash}`;
    }
  }

  // ---- Catalog ----------------------------------------------------------------------------------------------------

  /** @returns {Promise<{text: string, items: object[]}>} the first catalog that answers, its items checked */
  async function readCatalog() {
    let lastError = null;
    for (const url of CATALOGS) {
      try {
        const response = await fetch(url, { cache: "no-cache" });
        if (!response.ok) throw new Error(`${url}: ${response.status}`);
        const text = await response.text();
        const catalog = JSON.parse(text);
        const items = (Array.isArray(catalog.extensions) ? catalog.extensions : [])
          .filter((item) => item && KINDS.includes(item.kind) && typeof item.id === "string" && !RETIRED.has(item.id))
          .map(newestVersion)
          .filter((item) => typeof item.name === "string")
          .map((item) => ({ ...item, tab: tabOf(item) }))
          .sort((a, b) => a.name.localeCompare(b.name));
        if (!items.length) throw new Error(`${url}: no element`);
        return { text, items };
      } catch (error) {
        lastError = error;
      }
    }
    throw lastError || new Error("no catalog");
  }

  const isImage = (url) => typeof url === "string" && url.startsWith("https://");
  const asText = (value) => (typeof value === "string" ? value : "");
  const tagsOf = (item) => (Array.isArray(item.tags) ? item.tags.filter((t) => typeof t === "string") : []);
  const permissionsOf = (item) => (Array.isArray(item.permissions) ? item.permissions.filter((p) => typeof p === "string") : []);

  function shot(item, eager) {
    if (!isImage(item.preview)) {
      return el("div", { class: "shot glyph", "aria-hidden": "true" }, [el("span", { text: Array.from(item.name)[0] })]);
    }
    const img = el("img", { src: item.preview, alt: "", loading: eager ? "eager" : "lazy", decoding: "async", width: "1280", height: "720" });
    const frame = el("div", { class: "shot" }, [img]);
    img.addEventListener("load", () => frame.classList.add("loaded"), { once: true });
    img.addEventListener("error", () => frame.replaceWith(shot({ ...item, preview: "" }, false)), { once: true });
    return frame;
  }

  function installRow(item, texts) {
    const command = `ampify install ${item.id}`;
    const copy = el("button", { type: "button", class: "copy", text: texts.copy, "data-done": texts.copied });
    wireCopy(copy, () => command);
    return el("div", { class: "cmd" }, [el("code", { text: command }), copy]);
  }

  function card(item, texts, index, onOpen) {
    const open = el("button", { type: "button", class: "item-open", "aria-haspopup": "dialog" }, [
      el("span", { class: "sr", text: `${texts.details}: ${item.name}` }),
    ]);
    open.addEventListener("click", () => onOpen(item, open));
    const node = el("article", { class: "item", "data-kind": item.tab }, [
      shot(item, index < 3),
      el("div", { class: "item-body" }, [
        el("p", { class: "kind", text: texts.kinds[item.kind] }),
        el("h3", {}, [document.createTextNode(item.name), el("small", { text: `v${asText(item.version)}` })]),
        el("p", { class: "desc", text: asText(item.description) }),
        installRow(item, texts),
      ]),
      open,
    ]);
    return node;
  }

  // ---- Detail dialog ----------------------------------------------------------------------------------------------

  function makeDialog(texts) {
    const dialog = el("dialog", { class: "detail", "aria-labelledby": "detail-title", "data-lenis-prevent": "" });
    document.body.append(dialog);
    let opener = null;

    const close = () => {
      if (!dialog.open || dialog.classList.contains("closing")) return;
      if (reducedMotion.matches) { dialog.close(); return; }
      dialog.classList.add("closing");
      dialog.addEventListener("animationend", () => { dialog.classList.remove("closing"); dialog.close(); }, { once: true });
    };
    dialog.addEventListener("cancel", (event) => { event.preventDefault(); close(); });
    dialog.addEventListener("click", (event) => { if (event.target === dialog) close(); });
    dialog.addEventListener("close", () => {
      if (location.hash) history.replaceState(null, "", location.pathname + location.search);
      if (opener) opener.focus({ preventScroll: true });
    });

    const show = (item, from) => {
      opener = from || null;
      const permissions = permissionsOf(item);
      const facts = el("dl", { class: "facts" }, [
        el("dt", { text: texts.version }), el("dd", { text: asText(item.version) }),
        el("dt", { text: texts.by }), el("dd", { text: asText(item.author) }),
        item.kind === "theme" || item.kind === "snippet" ? null : el("dt", { text: texts.permissions }),
        item.kind === "theme" || item.kind === "snippet" ? null
          : el("dd", { text: permissions.length ? permissions.join(", ") : texts.noPermission }),
      ]);
      const closeButton = el("button", { type: "button", class: "close", "aria-label": texts.close, text: "×" });
      closeButton.addEventListener("click", close);
      dialog.replaceChildren(el("div", { class: "detail-in" }, [
        closeButton,
        shot(item, true),
        el("div", { class: "detail-text" }, [
          el("p", { class: "kind", text: texts.kinds[item.kind] }),
          el("h2", { id: "detail-title", text: item.name }),
          el("p", { class: "desc", text: asText(item.description) }),
          el("div", { class: "tags" }, tagsOf(item).map((tag) => el("span", { text: tag }))),
          facts,
          el("p", { class: "how", text: texts.inApp }),
          installRow(item, texts),
          texts.pages.has(item.id) ? el("p", { class: "page-link" }, [
            el("a", { href: `${texts.base}market/${encodeURIComponent(item.id)}.html`, text: `${texts.itemPage} →` }),
          ]) : null,
        ]),
      ]));
      history.replaceState(null, "", `#${encodeURIComponent(item.id)}`);
      if (!dialog.open) dialog.showModal();
      closeButton.focus({ preventScroll: true });
    };
    return { show, close };
  }

  // ---- Shelves -----------------------------------------------------------------------------------------------------

  // The Marketplace's own two lists (apps/marketplace/main.js): the groups of the snippets and the extensions, and the
  // extensions that only change what is shown, listed with the snippets.
  const SHELVES = {
    player: ["fullscreen-background", "mini-player", "minimal-fullscreen", "minimal-mini-player", "now-playing"],
    playbar: ["display-equalizer", "hi-res-badge", "hover-time", "progress-line", "volume-percentage"],
    artwork: ["album-colors", "animated-cover", "artwork-beat", "artwork-filters", "large-album-artwork", "spinning-artwork"],
    lyrics: ["lyrics-style", "sing", "song-panel"],
    window: ["artist-backdrop", "declutter", "round-corners", "sidebar-style"],
    sound: ["ab-loop", "airplay-remote", "automix", "keyboard-skip", "playback-guard", "playback-speed", "sleep-timer"],
    queue: ["explicit-filter", "queue-flow", "skip-list"],
    sharing: ["bookmarks", "copy-link", "discord-presence", "scrobbler", "spotify-follow"],
    developer: [],
    other: [],
  };
  const LOOKS = ["animated-cover", "hi-res-badge", "hover-time", "volume-percentage"];
  const SHELF_NAMES = Object.keys(SHELVES);
  const shelfOf = (item) => SHELF_NAMES.find((name) => SHELVES[name].includes(item.id))
    || tagsOf(item).find((tag) => SHELF_NAMES.includes(tag)) || "other";
  const tabOf = (item) =>
    (item.kind === "extension" && (LOOKS.includes(item.id) || tagsOf(item).includes("look")) ? "snippet" : item.kind);

  // The items under their titles: by kind when every kind shows, else snippets and extensions by shelf.
  function groupsOf(items, shownKinds, texts) {
    const shelved = (kind) => shownKinds.length && (kind === "snippet" || kind === "extension");
    const titled = shownKinds.length !== 1;
    return KINDS.flatMap((kind) => {
      const ofKind = items.filter((item) => item.tab === kind);
      return shelved(kind)
        ? SHELF_NAMES.map((name) => ({ title: texts.shelves[name], items: ofKind.filter((item) => shelfOf(item) === name) }))
        : [{ title: titled ? texts.kindsPlural[kind] : "", items: ofKind }];
    }).filter((group) => group.items.length);
  }

  // ---- Marketplace and galleries ----------------------------------------------------------------------------------

  function readTexts(gallery) {
    const d = gallery.dataset;
    return {
      copy: d.copy, copied: d.copied, by: d.by, permissions: d.permissions, noPermission: d.noPermission,
      search: d.search, empty: d.empty, error: d.error, all: d.all, details: d.details, close: d.close,
      version: d.version, inApp: d.inApp, updated: d.updated, count: d.count, moreTags: d.moreTags,
      kinds: { theme: d.kindTheme, snippet: d.kindSnippet, extension: d.kindExtension, app: d.kindApp },
      kindsPlural: { theme: d.pluralTheme, snippet: d.pluralSnippet, extension: d.pluralExtension, app: d.pluralApp },
      shelves: JSON.parse(d.shelves || "{}"),
    };
  }

  function matches(item, state) {
    if (state.kinds.length && !state.kinds.includes(item.tab)) return false;
    if (state.tag && !tagsOf(item).includes(state.tag)) return false;
    if (!state.query) return true;
    const haystack = [item.name, item.id, asText(item.description), ...tagsOf(item)].join(" ").toLowerCase();
    return haystack.includes(state.query);
  }

  // Tabs over the kinds (only on the Marketplace page); a pill slides under the chosen one.
  function renderTabs(texts, allKinds, onPick) {
    const list = el("div", { class: "tabs", role: "tablist", "aria-label": texts.all });
    const pill = el("span", { class: "tab-pill", "aria-hidden": "true" });
    const choices = [{ key: "", label: texts.all }, ...allKinds.map((k) => ({ key: k, label: texts.kindsPlural[k] }))];
    const buttons = choices.map((choice, i) => {
      const button = el("button", { type: "button", role: "tab", "aria-selected": String(i === 0), "data-kind": choice.key },
        [el("span", { text: choice.label }), el("span", { class: "n" })]);
      button.addEventListener("click", () => onPick(choice.key));
      return button;
    });
    list.append(pill, ...buttons);
    const movePill = () => {
      const on = buttons.find((b) => b.getAttribute("aria-selected") === "true");
      if (!on) return;
      pill.style.width = `${on.offsetWidth}px`;
      pill.style.transform = `translateX(${on.offsetLeft}px)`;
    };
    new ResizeObserver(movePill).observe(list);
    return {
      node: list,
      select(key) {
        buttons.forEach((b) => b.setAttribute("aria-selected", String(b.dataset.kind === key)));
        movePill();
      },
      counts(items) {
        buttons.forEach((b) => {
          const n = b.dataset.kind ? items.filter((it) => it.tab === b.dataset.kind).length : items.length;
          b.querySelector(".n").textContent = String(n);
        });
        movePill();
      },
    };
  }

  function renderTagRow(texts, onPick) {
    const row = el("div", { class: "tag-row", role: "group" });
    let current = "";
    return {
      node: row,
      fill(tags, chosen) {
        current = chosen;
        row.replaceChildren(...tags.map((tag) => {
          const button = el("button", { type: "button", "aria-pressed": String(tag === current), text: tag });
          button.addEventListener("click", () => onPick(tag === current ? "" : tag));
          return button;
        }));
      },
    };
  }

  async function initGallery(gallery) {
    const status = gallery.querySelector(".status");
    const texts = readTexts(gallery);
    // The cards written when the site was built: shown until the live catalog answers, and the elements they list
    // have a page of their own.
    const staticGrid = gallery.querySelector("[data-static]");
    texts.pages = new Set(staticGrid ? [...staticGrid.querySelectorAll("[data-id]")].map((n) => n.dataset.id) : []);
    texts.itemPage = staticGrid ? staticGrid.dataset.pageLabel : "";
    texts.base = document.body.dataset.base || "/";
    const fixedKinds = (gallery.dataset.kinds || "").split(",").filter((k) => KINDS.includes(k));
    const withTabs = gallery.hasAttribute("data-tabs");
    const state = { kinds: fixedKinds, tag: "", query: "" };
    const dialog = makeDialog(texts);
    let items = [];
    let lastText = "";

    const search = el("input", { type: "search", placeholder: texts.search, "aria-label": texts.search, autocomplete: "off" });
    const tagRow = renderTagRow(texts, (tag) => { state.tag = tag; draw(); });
    const tabs = withTabs ? renderTabs(texts, KINDS, (kind) => {
      state.kinds = kind ? [kind] : [];
      state.tag = "";
      tabs.select(kind);
      draw();
    }) : null;
    const grid = el("div", { class: "shelves", "aria-live": "polite" });
    const count = el("p", { class: "count" });
    const bar = el("div", { class: "filters" }, [tabs ? tabs.node : null, el("div", { class: "search-row" }, [search, count]), tagRow.node]);
    search.addEventListener("input", () => { state.query = search.value.trim().toLowerCase(); draw(); });

    const open = (item, from) => dialog.show(item, from);

    function draw() {
      const inKind = items.filter((item) => !state.kinds.length || state.kinds.includes(item.tab));
      const tags = [...new Set(inKind.flatMap(tagsOf))].sort();
      if (state.tag && !tags.includes(state.tag)) state.tag = "";
      tagRow.fill(tags, state.tag);
      const shown = items.filter((item) => matches(item, state));
      let drawn = 0;
      grid.replaceChildren(...groupsOf(shown, state.kinds, texts).map((group) => el("section", { class: "shelf" }, [
        group.title ? el("h2", { text: group.title }) : null,
        el("div", { class: "grid" }, group.items.map((item) => {
          const node = card(item, texts, drawn, open);
          if (!reducedMotion.matches) node.style.setProperty("--delay", `${Math.min(drawn, STAGGER_MAX) * STAGGER_MS}ms`);
          drawn += 1;
          return node;
        })),
      ])));
      count.textContent = texts.count.replace("{n}", String(shown.length));
      status.textContent = shown.length ? "" : texts.empty;
      status.hidden = shown.length > 0;
    }

    function openFromHash() {
      const id = decodeURIComponent(location.hash.slice(1));
      const item = id && items.find((it) => it.id === id);
      if (item) dialog.show(item, null);
    }

    async function load(isRefresh) {
      try {
        const result = await readCatalog();
        if (result.text === lastText) return;
        const first = !lastText;
        lastText = result.text;
        items = result.items;
        if (tabs) tabs.counts(items);
        draw();
        if (first) {
          if (staticGrid) staticGrid.remove();
          status.after(bar, grid);
          openFromHash();
        } else if (isRefresh) {
          status.hidden = false;
          status.textContent = texts.updated;
          setTimeout(() => { if (status.textContent === texts.updated) status.hidden = true; }, 4000);
        }
      } catch {
        if (!lastText) {
          status.textContent = texts.error;
          status.hidden = false;
        }
      }
    }

    // The catalog changes when an element is published: read it again every few minutes and when the tab comes back.
    let timer = 0;
    const schedule = () => {
      clearInterval(timer);
      if (!document.hidden) timer = setInterval(() => load(true), REFRESH_MS);
    };
    document.addEventListener("visibilitychange", () => {
      if (!document.hidden && lastText) load(true);
      schedule();
    });
    window.addEventListener("hashchange", openFromHash);
    await load(false);
    schedule();
  }

  // The home page's strip: a few elements of the live catalog with a picture, the most telling ones first.
  async function initStrip(strip) {
    const STRIP_SIZE = 6;
    const STRIP_FIRST = ["discord-presence", "artwork-beat", "mini-player", "automix", "artist-backdrop", "sing"];
    try {
      const { items } = await readCatalog();
      const shown = items.filter((it) => isImage(it.preview) && it.tab !== "theme");
      const picks = [...STRIP_FIRST.map((id) => shown.find((it) => it.id === id)).filter(Boolean),
        ...shown.filter((it) => !STRIP_FIRST.includes(it.id))].slice(0, STRIP_SIZE);
      const base = strip.dataset.market;
      strip.replaceChildren(...picks.map((item, i) => {
        const link = el("a", { class: "strip-item", href: `${base}#${encodeURIComponent(item.id)}` }, [
          shot(item, false),
          el("span", { class: "strip-name", text: item.name }),
        ]);
        reveal(link, i);
        return link;
      }));
      const total = strip.parentElement.querySelector("[data-total]");
      if (total) total.textContent = total.dataset.total.replace("{n}", String(items.length));
    } catch {
      strip.hidden = true;
    }
  }

  document.addEventListener("DOMContentLoaded", () => {
    initCopyButtons();
    initRepoLinks();
    initDoc();
    document.querySelectorAll("[data-find]").forEach(initFind);
    initReveal();
    initSections();
    document.querySelectorAll("[data-looks]").forEach(initLooks);
    document.querySelectorAll("[data-film]").forEach(initFilm);
    document.querySelectorAll("[data-loop]").forEach(initLoop);
    document.querySelectorAll("[data-gallery]").forEach(initGallery);
    document.querySelectorAll("[data-strip]").forEach(initStrip);
    initSmoothScroll();
  });
})();
