"""The highlights of a release (facts/whats_new.json), shown once after an update.

    python tools/whats_new.py new 2.1.0     start the file of a release: English drafts from the top of CHANGELOG.md
    python tools/whats_new.py check         every language filled, texts that fit, known pictures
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
MOST = 8  # kMostHighlights, src/core/kit/release_screen.hpp
LONGEST = {"title": 48, "text": 170}  # one line and three lines of the panel
SCENES = {"cover": [], "number": ["from", "to"], "tiles": [], "card": ["title", "detail"], "icon": ["glyph"],
          "looks": [], "bars": [], "lyrics": [], "window": []}
TARGETS = ("marketplace", "settings")
COMMENT = ("What the panel shown after an update puts forward, in every language. tools/whats_new.py starts this file, "
           "checks it and shows it in Apple Music. The full list of changes stays in CHANGELOG.md.")


def read_json(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def write_json(path, value):
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(json.dumps(value, ensure_ascii=False, indent=2) + "\n")


def languages():
    return ["en"] + [entry["code"] for entry in read_json(os.path.join(ROOT, "facts", "release.json"))["languages"]]


def drafts(changelog):
    """The first item of each part of the newest section, which is where a release's highlights usually are."""
    section = changelog.split("\n## ")[1] if "\n## " in changelog else ""
    found = []
    for part in section.split("\n### ")[1:]:
        items = re.findall(r"^- (.+(?:\n  .+)*)", part, re.M)
        if items:
            found.append(re.sub(r"\s+", " ", items[0]).replace("`", "").replace("**", ""))
    return found[:MOST]


def start(version, changelog, codes):
    def filled(text):
        return {code: text if code == "en" else "" for code in codes}
    return {"$comment": COMMENT, "version": version,
            "highlights": [{"title": filled(""), "text": filled(text), "scene": {"kind": "cover"}} for text in drafts(changelog)]}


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


def check(screen, codes):
    problems = []
    if not re.fullmatch(r"\d+\.\d+\.\d+", str(screen.get("version", ""))):
        problems.append("version: X.Y.Z expected")
    highlights = screen.get("highlights", [])
    if len(highlights) > MOST:
        problems.append(f"highlights: {len(highlights)}, {MOST} at most")
    for index, item in enumerate(highlights, 1):
        for key, longest in LONGEST.items():
            problems += text_problems(f"{index}.{key}", item.get(key), codes, longest)
        problems += scene_problems(f"{index}.scene", item.get("scene", {"kind": "cover"}), codes)
        if "opens" in item and item["opens"] not in TARGETS:
            problems.append(f"{index}.opens: one of {', '.join(TARGETS)}")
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
    if options.command == "new":
        with open(os.path.join(ROOT, "CHANGELOG.md"), encoding="utf-8") as handle:
            write_json(FILE, start(options.version, handle.read(), codes))
        print("facts/whats_new.json started: shorten the texts, pick the pictures, translate, then check")
        return 0
    if options.command == "check":
        return report(check(read_json(FILE), codes))
    tried = os.path.join(os.path.expanduser("~"), "Ampify", "whats_new.json")
    if options.off:
        if os.path.exists(tried):
            os.remove(tried)
        return 0
    screen = read_json(FILE)
    write_json(tried, screen)
    print("Shown from Settings > Ampify > See what's new. Run try --off when done.")
    return report(check(screen, codes))


if __name__ == "__main__":
    sys.exit(main())
