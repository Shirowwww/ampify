"""The highlights of the releases (facts/whats_new.json, the newest first), shown once after an update: those of the
releases the person did not have yet.

    python tools/whats_new.py new 2.1.0     start the highlights of a release: English drafts from the top of CHANGELOG.md
    python tools/whats_new.py check         the release is there, every language filled, texts that fit, known pictures
    python tools/whats_new.py try           show it in the installed Ampify: Settings > Ampify > See what's new
    python tools/whats_new.py try --off     back to the highlights built into Ampify

Each highlight has a title, a text, a picture and, when there is something to open, "opens". Pictures ("scene"):
{"kind": "cover"}, {"kind": "number", "from": 70, "to": 2, "unit": "%"}, {"kind": "tiles"}, {"kind": "looks"}, {"kind": "bars"},
{"kind": "lyrics"}, {"kind": "window"},
{"kind": "card", "title": "", "detail": "", "button": ""} and {"kind": "icon", "glyph": "E8D6"} (Segoe Fluent Icons).
A text is one string for every language, or one string per language code.
"""

import argparse
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FILE = os.path.join(ROOT, "facts", "whats_new.json")
MOST = 8  # of one panel: kMostHighlights, src/core/kit/release_screen.hpp
MOST_SMALL = 4  # drafts for a release without parts
LONGEST = {"title": 48, "text": 170}  # one line and three lines of the panel
LONGEST_CHANGE = 120  # what an item of CHANGELOG.md says first, in bold in the list of all changes: two lines
SCENES = {"cover": [], "number": ["from", "to"], "tiles": [], "card": ["title", "detail"], "icon": ["glyph"],
          "looks": [], "bars": [], "lyrics": [], "window": []}
TARGETS = ("marketplace", "settings")
COMMENT = ("What the panel shown after an update puts forward, in every language, the newest release first. "
           "tools/whats_new.py starts this file, checks it and shows it in Apple Music. The full list of changes stays in "
           "CHANGELOG.md.")


def read_json(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def write_json(path, value):
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(json.dumps(value, ensure_ascii=False, indent=2) + "\n")


def languages():
    return ["en"] + [entry["code"] for entry in read_json(os.path.join(ROOT, "facts", "release.json"))["languages"]]


def drafts(changelog):
    """The first item of each part of the newest section, which is where a release's highlights usually are, or the first
    items of a small release, which has no parts."""
    section = changelog.split("\n## ")[1] if "\n## " in changelog else ""
    whole, *parts = section.split("\n### ")
    items = [re.findall(r"^- (.+(?:\n  .+)*)", part, re.M) for part in parts or [whole]]
    found = [item for part in items for item in part[:1 if parts else MOST_SMALL]]
    return [re.sub(r"\s+", " ", item).replace("`", "").replace("**", "") for item in found][:MOST]


def start(version, changelog, codes):
    def filled(text):
        return {code: text if code == "en" else "" for code in codes}
    return {"version": version,
            "highlights": [{"title": filled(""), "text": filled(text), "scene": {"kind": "cover"}} for text in drafts(changelog)]}


def with_release(screens, release):
    """The release first, in place of an earlier draft of it. Releases the panel has no room for any more are left out."""
    kept, count = [release], len(release["highlights"])
    for earlier in screens.get("releases", []):
        if earlier["version"] == release["version"]:
            continue
        if count >= MOST:
            break
        kept.append(earlier)
        count += len(earlier["highlights"])
    return {"$comment": COMMENT, "releases": kept}


def text_problems(where, value, codes, longest=None):
    if isinstance(value, str):
        return [] if value else [f"{where}: empty"]
    if not isinstance(value, dict):
        return [f"{where}: missing"]
    problems = [f"{where}: {code} is missing" for code in codes if not value.get(code)]
    problems += [f"{where}: unknown language {code}" for code in value if code not in codes]
    if longest:
        problems += [f"{where}: {code} has {len(text)} characters, {longest} at most"
                     for code, text in value.items() if len(text) > longest]
    return problems


def scene_problems(where, scene, codes):
    kind = scene.get("kind") if isinstance(scene, dict) else None
    if kind not in SCENES:
        return [f"{where}: unknown picture {kind!r} (one of {', '.join(SCENES)})"]
    problems = [f"{where}: {kind} needs {key}" for key in SCENES[kind] if key not in scene]
    for key in ("unit", "title", "detail", "button"):
        if key in scene:
            problems += text_problems(f"{where}.{key}", scene[key], codes)
    if kind == "icon" and not re.fullmatch(r"[0-9A-Fa-f]{4}", str(scene.get("glyph", ""))):
        problems.append(f"{where}: glyph is four hexadecimal digits")
    return problems


def release_problems(release, codes):
    version = str(release.get("version", ""))
    problems = []
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        problems.append(f"version: X.Y.Z expected, not {version!r}")
    highlights = release.get("highlights", [])
    if not 1 <= len(highlights) <= MOST:
        problems.append(f"{version} highlights: {len(highlights)}, from 1 to {MOST} expected")
    for index, item in enumerate(highlights, 1):
        where = f"{version} {index}"
        for key, longest in LONGEST.items():
            problems += text_problems(f"{where}.{key}", item.get(key), codes, longest)
        problems += scene_problems(f"{where}.scene", item.get("scene", {"kind": "cover"}), codes)
        if "opens" in item and item["opens"] not in TARGETS:
            problems.append(f"{where}.opens: one of {', '.join(TARGETS)}")
    return problems


def numbers(version):
    return [int(part) for part in version.split(".")]


def section_of(changelog, version):
    found = re.search(rf"^## {re.escape(version)} \(\d{{4}}-\d\d-\d\d\)\n(.*?)(?=^## |\Z)", changelog, re.M | re.S)
    return found.group(1) if found else None


def changelog_problems(changelog, version):
    """The list of all changes: without the release's section the panel does not open at all."""
    section = section_of(changelog, version)
    if section is None:
        return [f"CHANGELOG.md: no section \"## {version} (date)\", the panel would not open"]
    problems = []
    for item in re.findall(r"^- (.+(?:\n  .+)*)", section, re.M):
        first = re.split(r"(?<=[.!?]) (?![a-z])|: ", re.sub(r" \([^()]*\)|`", "", re.sub(r"\s+", " ", item)))[0].rstrip(".")
        if len(first) > LONGEST_CHANGE:
            problems.append(f"CHANGELOG.md {version}: a first sentence of {len(first)} characters, {LONGEST_CHANGE} at most: {first}")
    return problems


def check(screens, codes, current):
    releases = screens.get("releases", [])
    problems = [problem for release in releases for problem in release_problems(release, codes)]
    if problems:
        return problems
    versions = [numbers(release["version"]) for release in releases]
    if versions != sorted(versions, reverse=True):
        problems.append("releases: the newest first")
    if numbers(current) not in versions:
        problems.append(f"releases: {current} has no highlights, run: python tools/whats_new.py new {current}")
    return problems


def report(problems):
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("new").add_argument("version")
    commands.add_parser("check")
    commands.add_parser("try").add_argument("--off", action="store_true")
    options = parser.parse_args()
    codes = languages()
    current = read_json(os.path.join(ROOT, "facts", "release.json"))["version"]
    with open(os.path.join(ROOT, "CHANGELOG.md"), encoding="utf-8") as handle:
        changelog = handle.read()
    if options.command == "new":
        write_json(FILE, with_release(read_json(FILE), start(options.version, changelog, codes)))
        print(f"{options.version} started in facts/whats_new.json: shorten the texts, pick the pictures, translate, then check")
        return 0
    if options.command == "check":
        return report(check(read_json(FILE), codes, current) + changelog_problems(changelog, current))
    tried = os.path.join(os.path.expanduser("~"), "Ampify", "whats_new.json")
    if options.off:
        if os.path.exists(tried):
            os.remove(tried)
        return 0
    screen = read_json(FILE)
    write_json(tried, screen)
    print("Shown from Settings > Ampify > See what's new. Run try --off when done.")
    return report(check(screen, codes, current))


if __name__ == "__main__":
    sys.exit(main())
