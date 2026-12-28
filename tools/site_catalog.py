"""Write one page per catalog element for the website (docs/_items/<id>.md).

The Marketplace pages of the site read the catalog live in the browser; these pages give every element an address
of its own that search engines and link previews can read without running JavaScript. Run it after a catalog
publication:

    python tools/site_catalog.py [--catalog ../ampify-catalog]
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ITEMS_DIR = REPO / "docs" / "_items"
SITE_JS = REPO / "docs" / "assets" / "site.js"
CATALOG_FILE = "catalog-1.5.json"
SOURCE_URL = "https://github.com/Shirowwww/ampify-catalog/tree/main/sources/"
KINDS = ("theme", "snippet", "extension", "app")
HEADER = "# Written by tools/site_catalog.py from the public catalog: edit the catalog, then run it again.\n"


# What would let a contributed README run code on the site: HTML (not <https://...>), kramdown's {: } and {:: }, the
# end of the raw block, script links and entities that could spell one.
UNSAFE_README = re.compile(r"<(?!https?://)[a-z/!?]|\{:|\{%-?\s*endraw|(?:javascript|vbscript|data)\s*:|&#|&(?:colon|tab|newline);", re.IGNORECASE)


def retired_ids(site_js: str) -> set[str]:
    """The ids the site hides, read from site.js so the two lists cannot drift apart."""
    found = re.search(r"const RETIRED = new Set\(\[(.*?)\]\)", site_js, re.DOTALL)
    return set(re.findall(r'"([a-z0-9-]+)"', found.group(1))) if found else set()


def shelves(site_js: str) -> tuple[dict[str, list[str]], list[str]]:
    """The groups of the galleries and the extensions listed with the snippets, read from site.js as well."""
    table = re.search(r"const SHELVES = \{(.*?)\n\s*\};", site_js, re.DOTALL).group(1)
    looks = re.search(r"const LOOKS = \[(.*?)\]", site_js, re.DOTALL).group(1)
    ids = r'"([a-z0-9-]+)"'
    return {name: re.findall(ids, row) for name, row in re.findall(r"(\w+): \[(.*?)\]", table)}, re.findall(ids, looks)


SHELVES, LOOKS = shelves(SITE_JS.read_text(encoding="utf-8"))


def shelf_of(item: dict) -> str:
    """As shelfOf of site.js: where an element is written, else the first of its tags that names a group."""
    written = [name for name, ids in SHELVES.items() if item["id"] in ids]
    return (written + [tag for tag in strings(item.get("tags")) if tag in SHELVES] + ["other"])[0]


def tab_of(item: dict) -> str:
    """As tabOf of site.js: an extension that only changes what is shown is listed with the snippets."""
    look = item["kind"] == "extension" and (item["id"] in LOOKS or "look" in strings(item.get("tags")))
    return "snippet" if look else item["kind"]


def newest(item: dict) -> dict:
    """An entry is its first version; later ones are in `newer`, oldest first."""
    newer = [v for v in item.get("newer") or [] if isinstance(v, dict)]
    merged = {**item, **newer[-1]} if newer else dict(item)
    merged["id"], merged["kind"] = item["id"], item["kind"]
    merged.pop("newer", None)
    return merged


def readme_body(text: str) -> str:
    """The README without its first heading (the page has its own), kept away from Liquid."""
    lines = text.replace("\r\n", "\n").strip().split("\n")
    if lines and lines[0].startswith("# "):
        lines = lines[1:]
    body = "\n".join(lines).strip()
    if unsafe := UNSAFE_README.search(body):
        print(f"README left out, it contains {unsafe.group()!r}: {text[:40]!r}", file=sys.stderr)
        return ""
    return f"{{% raw %}}\n{body}\n{{% endraw %}}\n" if body else ""


def strings(value) -> list[str]:
    return [v for v in value if isinstance(v, str)] if isinstance(value, list) else []


def page(item: dict, readme: str) -> str:
    """Front matter in JSON scalars (valid YAML), then the README."""
    fields = {
        "item_id": item["id"],
        "title": item.get("name") or item["id"],
        "element": item["kind"],
        "tab": tab_of(item),
        "shelf": shelf_of(item),
        "version": item.get("version", ""),
        "author": item.get("author", ""),
        "description": item.get("description", ""),
        "preview": item.get("preview", "") if str(item.get("preview", "")).startswith("https://") else "",
        "tags": strings(item.get("tags")),
        "permissions": strings(item.get("permissions")),
        "min_ampify": item.get("minAmpify", ""),
        "source": SOURCE_URL + item["id"],
        "excerpt_separator": "",
    }
    front = "\n".join(f"{key}: {json.dumps(value, ensure_ascii=False)}" for key, value in fields.items())
    return f"---\n{HEADER}{front}\n---\n{readme_body(readme)}"


def elements(catalog: dict, retired: set[str]) -> list[dict]:
    items = [newest(x) for x in catalog.get("extensions", []) if isinstance(x, dict) and x.get("kind") in KINDS]
    return [x for x in items if re.fullmatch(r"[a-z0-9-]+", x.get("id", "")) and x["id"] not in retired]


def write_pages(catalog_dir: Path, out_dir: Path) -> int:
    catalog = json.loads((catalog_dir / CATALOG_FILE).read_text(encoding="utf-8"))
    items = elements(catalog, retired_ids(SITE_JS.read_text(encoding="utf-8")))
    if not items:
        raise ValueError(f"no element in {CATALOG_FILE}: pages left as they are")
    out_dir.mkdir(parents=True, exist_ok=True)
    wanted = set()
    for item in items:
        readme = catalog_dir / "sources" / item["id"] / "README.md"
        text = page(item, readme.read_text(encoding="utf-8") if readme.is_file() else "")
        target = out_dir / f"{item['id']}.md"
        wanted.add(target.name)
        with open(target, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
    for stale in out_dir.glob("*.md"):
        if stale.name not in wanted:
            stale.unlink()
    return len(items)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--catalog", type=Path, default=REPO.parent / "ampify-catalog", help="clone of ampify-catalog")
    args = parser.parse_args()
    if not (args.catalog / CATALOG_FILE).is_file():
        print(f"No {CATALOG_FILE} in {args.catalog}", file=sys.stderr)
        return 1
    print(f"{write_pages(args.catalog, ITEMS_DIR)} pages in {ITEMS_DIR.relative_to(REPO)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
