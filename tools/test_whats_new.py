"""facts/whats_new.json and the tool that checks it. Run with: python -m unittest test_whats_new (in tools/)."""

import copy
import os
import unittest

import whats_new

CODES = ["en", "fr"]
ITEM = {"title": {"en": "Title", "fr": "Titre"}, "text": {"en": "Text", "fr": "Texte"}, "scene": {"kind": "tiles"}}


def screens(*versions, items=1):
    return {"releases": [{"version": version, "highlights": [copy.deepcopy(ITEM) for _ in range(items)]} for version in versions]}


class Highlights(unittest.TestCase):
    def broken(self, change):
        broken = screens("1.2.3")
        change(broken["releases"][0]["highlights"][0])
        return " ".join(whats_new.check(broken, CODES, "1.2.3"))

    def test_the_file_of_the_repository_is_complete_and_has_the_release_being_made(self):
        current = whats_new.read_json(os.path.join(whats_new.ROOT, "facts", "release.json"))["version"]
        with open(os.path.join(whats_new.ROOT, "CHANGELOG.md"), encoding="utf-8") as handle:
            self.assertEqual(whats_new.changelog_problems(handle.read(), current), [])
        self.assertEqual(whats_new.check(whats_new.read_json(whats_new.FILE), whats_new.languages(), current), [])

    def test_a_complete_screen_has_no_problem(self):
        self.assertEqual(whats_new.check(screens("1.2.3", "1.0.0"), CODES, "1.2.3"), [])
        self.assertEqual(whats_new.check(screens("1.3.0", "1.2.3"), CODES, "1.2.3"), [])

    def test_a_release_without_highlights_is_refused(self):
        self.assertIn("1.2.4 has no highlights", " ".join(whats_new.check(screens("1.2.3"), CODES, "1.2.4")))
        self.assertIn("1.10.0 has no highlights", " ".join(whats_new.check(screens("1.9.0"), CODES, "1.10.0")))
        self.assertIn("1.2.3 has no highlights", " ".join(whats_new.check(screens("1.3.0", "1.2.2"), CODES, "1.2.3")))
        self.assertIn("from 1 to 8", " ".join(whats_new.check(screens("1.2.3", items=0), CODES, "1.2.3")))

    def test_a_release_without_its_section_or_with_a_long_first_sentence_is_refused(self):
        changelog = "# Changelog\n\n## 1.2.3 (2027-01-02)\n\nSummary.\n\n- Short (#4): then\n  {0}.\n- {1}. Short.\n\n## 1.2.2 (2027-01-01)\n\n- {0}.\n"

        self.assertEqual(whats_new.changelog_problems(changelog.format("x" * 200, "y" * 120), "1.2.3"), [])
        self.assertIn("121 characters", " ".join(whats_new.changelog_problems(changelog.format("x" * 200, "y" * 121), "1.2.3")))
        self.assertIn('no section "## 1.2.4 (date)"', " ".join(whats_new.changelog_problems(changelog, "1.2.4")))

    def test_the_releases_are_the_newest_first(self):
        self.assertIn("the newest first", " ".join(whats_new.check(screens("1.2.3", "1.3.0"), CODES, "1.2.3")))

    def test_a_missing_language_a_long_text_and_an_unknown_picture_are_named(self):
        self.assertIn("1.2.3 1.title: fr is missing", self.broken(lambda item: item["title"].update(fr="")))
        self.assertIn("1.2.3 1.text: en has 200", self.broken(lambda item: item["text"].update(en="x" * 200)))
        self.assertIn("unknown picture 'film'", self.broken(lambda item: item.update(scene={"kind": "film"})))
        self.assertIn("number needs to", self.broken(lambda item: item.update(scene={"kind": "number", "from": 1})))
        self.assertIn("1.2.3 1.opens", self.broken(lambda item: item.update(opens="moon")))

    def test_a_new_screen_takes_the_first_change_of_each_part(self):
        changelog = "# Changelog\n\n## Unreleased\n\n### Themes\n\n- A `fluid`\n  background.\n- Two.\n\n### Player\n\n- Quiet.\n\n## 1.0.0\n\n### Old\n\n- No.\n"

        release = whats_new.start("1.1.0", changelog, CODES)

        self.assertEqual([item["text"]["en"] for item in release["highlights"]], ["A fluid background.", "Quiet."])
        self.assertIn("1.1.0 1.title: fr is missing", whats_new.check({"releases": [release]}, CODES, "1.1.0"))

    def test_a_small_release_without_parts_drafts_its_first_changes(self):
        changelog = "# Changelog\n\n## Unreleased\n\nSummary.\n\n- One\n  thing.\n- Two.\n- Three.\n- Four.\n- Five.\n\n## 1.0.0\n\n- No.\n"

        self.assertEqual(whats_new.drafts(changelog), ["One thing.", "Two.", "Three.", "Four."])

    def test_a_new_release_goes_first_and_those_without_room_leave(self):
        def after(earlier):
            kept = whats_new.with_release(earlier, screens("1.3.0", items=3)["releases"][0])
            return [release["version"] for release in kept["releases"]]

        self.assertEqual(after(screens("1.2.0", "1.1.0")), ["1.3.0", "1.2.0", "1.1.0"])
        self.assertEqual(after(screens("1.3.0", "1.2.0")), ["1.3.0", "1.2.0"])
        self.assertEqual(after(screens("1.2.0", "1.1.0", items=5)), ["1.3.0", "1.2.0"])


if __name__ == "__main__":
    unittest.main()
