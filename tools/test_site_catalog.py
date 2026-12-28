import contextlib
import io
import json
import re
import tempfile
import unittest
from pathlib import Path

import site_catalog

ROOT = Path(__file__).resolve().parent.parent


class SiteCatalogTests(unittest.TestCase):
    def test_newest_version_wins_but_keeps_id_and_kind(self):
        item = {"id": "a", "kind": "theme", "version": "1.0.0", "newer": [{"version": "1.1.0", "kind": "x"}]}
        merged = site_catalog.newest(item)
        self.assertEqual(merged["version"], "1.1.0")
        self.assertEqual(merged["kind"], "theme")
        self.assertNotIn("newer", merged)

    def test_retired_and_malformed_elements_are_left_out(self):
        catalog = {"extensions": [
            {"id": "kept", "kind": "extension"},
            {"id": "old", "kind": "snippet"},
            {"id": "../evil", "kind": "theme"},
            {"id": "odd", "kind": "plugin"},
        ]}
        ids = [x["id"] for x in site_catalog.elements(catalog, {"old"})]
        self.assertEqual(ids, ["kept"])

    def test_retired_ids_are_read_from_site_js(self):
        js = 'const RETIRED = new Set([\n  "ember", "dark-lyrics",\n]);'
        self.assertEqual(site_catalog.retired_ids(js), {"ember", "dark-lyrics"})

    def test_the_site_hides_what_ampify_retires(self):
        table = (ROOT / "src/core/theme/retired.cpp").read_text(encoding="utf-8").split("kRetired[] = {")[1].split("\n};")[0]
        site = (ROOT / "docs/assets/site.js").read_text(encoding="utf-8")
        self.assertEqual(site_catalog.retired_ids(site), set(re.findall(r'\.id = "([a-z0-9-]+)"', table)))

    def test_an_extension_that_only_changes_the_look_is_listed_with_the_snippets(self):
        self.assertEqual(site_catalog.tab_of({"id": "hi-res-badge", "kind": "extension"}), "snippet")
        self.assertEqual(site_catalog.shelf_of({"id": "hi-res-badge", "kind": "extension"}), "playbar")
        self.assertEqual(site_catalog.tab_of({"id": "new", "kind": "extension", "tags": ["look"]}), "snippet")
        self.assertEqual(site_catalog.shelf_of({"id": "new", "kind": "extension", "tags": ["odd", "lyrics"]}), "lyrics")
        self.assertEqual(site_catalog.shelf_of({"id": "new", "kind": "extension"}), "other")

    def test_the_site_groups_as_the_marketplace_does(self):
        app = (ROOT / "apps/marketplace/main.js").read_text(encoding="utf-8")
        self.assertEqual(site_catalog.shelves(app), (site_catalog.SHELVES, site_catalog.LOOKS))
        everywhere = [id for ids in site_catalog.SHELVES.values() for id in ids]
        self.assertEqual(len(everywhere), len(set(everywhere)), "an element is on two shelves")

    def test_every_snippet_and_extension_here_has_a_shelf(self):
        written = {id for ids in site_catalog.SHELVES.values() for id in ids}
        for folder in ("extensions", "examples", "themes/snippets"):
            for path in (ROOT / folder).glob("*/manifest.json"):
                manifest = json.loads(path.read_text(encoding="utf-8"))
                if manifest["kind"] in ("extension", "snippet") and "developer" not in manifest.get("tags", []):
                    with self.subTest(manifest["id"]):
                        self.assertIn(manifest["id"], written)

    def test_readme_loses_its_heading_and_is_kept_from_liquid(self):
        body = site_catalog.readme_body("# Name\r\n\r\nUses {{ braces }}.\r\n")
        self.assertTrue(body.startswith("{% raw %}\nUses {{ braces }}."))
        self.assertTrue(body.rstrip().endswith("{% endraw %}"))
        self.assertEqual(site_catalog.readme_body("# Only a title"), "")

    def test_readme_that_could_run_code_is_left_out(self):
        for text in ("<script>x</script>", "a {% endraw %} b", "a {%- endraw -%} b", "# T {: onclick='x'}",
                     "{::nomarkdown}", "[a](javascript:x)", "[a](java&#115;cript:x)", "[a](javascript&colon;x)"):
            with self.subTest(text), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(site_catalog.readme_body(text), "")
        self.assertIn("<https://a.b>", site_catalog.readme_body("See <https://a.b>, 1 < 2."))

    def test_catalog_without_elements_keeps_the_pages(self):
        with tempfile.TemporaryDirectory() as tmp:
            page = Path(tmp, "kept.md")
            page.write_text("x", encoding="utf-8")
            Path(tmp, site_catalog.CATALOG_FILE).write_text("{}", encoding="utf-8")
            with self.assertRaises(ValueError):
                site_catalog.write_pages(Path(tmp), Path(tmp))
            self.assertTrue(page.exists())

    def test_front_matter_escapes_quotes_and_drops_non_https_previews(self):
        text = site_catalog.page({"id": "q", "kind": "app", "name": 'Say "hi": now', "preview": "http://x"}, "")
        front = dict(line.split(": ", 1) for line in text.split("---")[1].strip().splitlines()[1:])
        self.assertEqual(json.loads(front["title"]), 'Say "hi": now')
        self.assertEqual(json.loads(front["preview"]), "")

    def test_stale_pages_are_removed(self):
        with tempfile.TemporaryDirectory() as tmp:
            catalog_dir, out = Path(tmp, "cat"), Path(tmp, "out")
            catalog_dir.mkdir()
            out.mkdir()
            (out / "gone.md").write_text("old", encoding="utf-8")
            catalog = {"extensions": [{"id": "here", "kind": "theme", "name": "Here"}]}
            (catalog_dir / site_catalog.CATALOG_FILE).write_text(json.dumps(catalog), encoding="utf-8")
            self.assertEqual(site_catalog.write_pages(catalog_dir, out), 1)
            self.assertEqual(sorted(p.name for p in out.iterdir()), ["here.md"])

    def test_every_guide_is_in_the_sidebar_once(self):
        docs = Path(__file__).resolve().parent.parent / "docs"
        listed = re.findall(r"url: (\S+\.html)", (docs / "_data" / "guides.yml").read_text(encoding="utf-8"))
        folders = [docs, docs / "themes", docs / "extensions", docs / "development"]
        pages = {"/" + page.relative_to(docs).with_suffix(".html").as_posix() for folder in folders for page in folder.glob("*.md")}
        self.assertEqual(sorted(listed), sorted(pages - {"/README.html", "/documentation.html"}))


if __name__ == "__main__":
    unittest.main()
