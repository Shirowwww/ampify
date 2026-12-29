---
title: Publishing
description: Publish a theme, snippet, extension or app for Apple Music in the Ampify Marketplace, and what is checked.
---

# Publishing

The Marketplace lists the public catalog,
[Shirowwww/ampify-catalog](https://github.com/Shirowwww/ampify-catalog), with the readable sources of every element.

## Propose an element in five steps

You need Ampify and a GitHub account, not git.

1. Start from a template: `ampify new theme my-theme` (or `snippet`, `extension`, `app`). The folder name is the id.
2. Add `preview.jpg` or `preview.png` (1280 by 720, taken in Apple Music) and `"preview": "preview.jpg"` in the
   manifest. Cover the lyrics and anything personal.
3. Run `ampify validate my-theme`, and `ampify test my-extension` for an extension or an app.
4. Install the [GitHub CLI](https://cli.github.com), sign in with `gh auth login`, then `ampify publish my-theme`. It
   opens the pull request.
5. Read the check's comment on the pull request. Fix what it lists and publish again. A maintainer then reads the code
   and merges it.

Replace `your-github-username` in the manifest first. Without `gh`, `ampify publish` prints the steps for the browser.
`--dry-run` shows the plan without any network call. A `README.md` in the folder is shown on the element's page,
without images.

For an update, raise `version` and publish again.

## Review

The check refuses:

- an invalid manifest, or no preview;
- a `version` that is not higher than the catalog's;
- an API used without its permission;
- minified or obfuscated code;
- changes to `packages/` or `catalog.json`.

A maintainer reads the code before merging: that is the main protection against a malicious element. A bot then packs
it and updates the catalog. A published archive never changes.

## What install checks

`ampify install` and the Marketplace check, in order:

1. The id is in the catalog, and the address is `https://`.
2. Name, author, description and permissions are shown; without `--yes` you must answer "y".
3. The archive has the catalog's SHA-256.
4. No file name is absolute or has `..`, `\` or control characters, and there is no symbolic link.
5. The manifest matches the entry's id, kind, version and permissions.
6. Only then is it put in place; the old version stays until then.

Nothing downloaded runs during the install. `ampify install` leaves the element off; the Marketplace turns it on. The
`developer` tag lists an element under **Developers**.

## Updates

Once a day, while Apple Music is closed, installed elements update with the same checks, and keep their settings. A
version asking for a new permission waits for you: **Update** on its card. `ampify update <id>` updates one by hand, and
**Update all** on the Installed tab every one that asks for nothing new. The tab also lists what was updated by itself in
the last seven days (`cache\own-updates.txt`). The log is `logs\update.log`.

## Catalog format

```json
{
  "catalogVersion": 1,
  "extensions": [
    {
      "id": "hello-extension",
      "name": "Hello",
      "version": "0.1.0",
      "kind": "extension",
      "author": "Shirowwww",
      "description": "Minimal example: writes to the log and keeps a launch counter.",
      "kitApi": "1.0",
      "url": "https://example.com/releases/hello-extension-0.1.0.zip",
      "sha256": "0000000000000000000000000000000000000000000000000000000000000000",
      "permissions": ["storage"]
    }
  ]
}
```

| Field | Required | Rule |
|---|---|---|
| `id`, `name`, `version`, `kind`, `author`, `description`, `kitApi` | yes | As in the [manifest](manifest.md); `id` is unique |
| `url` | yes | An `https://` `.zip` with `manifest.json` at its root |
| `sha256` | yes | Of the archive, 64 lowercase characters |
| `counted` | no | An `https://` address of the same archive that counts its downloads (read from 2.0.0) |
| `homepage`, `license`, `tags`, `permissions` | no | Copied from the manifest |
| `preview` | no | An `https://` `.png`, `.jpg` or `.jpeg` on the catalog's or archive's host |
| `translations` | no | Copied from the manifest, but not written by the tools yet |
| `minAmpify` | no | Oldest Ampify that takes this version (read from 1.3.0) |
| `newer` | no | Later versions: full entries, same `id`, `kind` and `author`, higher `version`, with `minAmpify` |

`ampify install <id>` takes `counted` first and falls back to `url`; both must give the archive of `sha256`. Updates, and
the elements Ampify installs by itself at its first start, only take `url`, so the count is of installs people chose.

`kit.manage` is refused in any entry. The schema, [catalog.schema.json](../../schemas/catalog.schema.json), refuses
unlisted fields. `versions.json`, pinned by the catalog, lists the tested Apple Music versions.

### Downloads and dates

`stats.json`, in the same folder as the catalog, is optional:

```json
{
  "statsFormat": 1,
  "elements": {
    "hello-extension": {"downloads": 1234, "added": "2026-10-31", "updated": "2026-12-28"}
  }
}
```

The Marketplace shows the downloads and marks what was updated in the last week; Discover orders its elements with them.
Ampify keeps its copy for a day, and does without the file when it is missing or damaged. The public catalog writes it
once a day from the downloads GitHub counts. Its schema is [stats.schema.json](../../schemas/stats.schema.json).

`ampify build <folder>` writes a zip and its entry for a catalog of your own (`--catalog`).

### Compatibility

| Ampify release | Catalog file it reads |
|---|---|
| 1.5.0 and later | `catalog-1.5.json` |
| 1.3.0 to 1.4.1 | `catalog-1.3.json` |
| 1.2.1 and older | `catalog.json` |

The bot writes an element to an older file only if those releases can install it.

- A version only newer releases understand goes in `newer`, not in the entry. A manifest with `minAmpify` does this.
- Releases before 1.5.0 refuse the whole catalog over one version they cannot read; later ones skip it.
- `catalog-1.5.json` also holds each name and description in the other languages, so the Marketplace shows them before an
  install. The older files leave `translations` out: their releases refuse the languages added later.
- `tools/pack.py` and `ampify build` write identical archives. Published ones are never packed again.
