"""facts/whats_new.json and the tool that checks it. Run with: python -m unittest test_whats_new (in tools/)."""

import copy
import unittest

import whats_new

CODES = ["en", "fr"]
SCREEN = {"version": "1.2.3", "highlights": [
    {"title": {"en": "Title", "fr": "Titre"}, "text": {"en": "Text", "fr": "Texte"}, "scene": {"kind": "tiles"}}]}


class Highlights(unittest.TestCase):
    def broken(self, change):
        screen = copy.deepcopy(SCREEN)
        change(screen["highlights"][0])
        return " ".join(whats_new.check(screen, CODES))

    def test_the_file_of_the_repository_is_complete(self):
        self.assertEqual(whats_new.check(whats_new.read_json(whats_new.FILE), whats_new.languages()), [])

    def test_a_complete_screen_has_no_problem(self):
        self.assertEqual(whats_new.check(SCREEN, CODES), [])

    def test_a_missing_language_a_long_text_and_an_unknown_picture_are_named(self):
        self.assertIn("1.title: fr is missing", self.broken(lambda item: item["title"].update(fr="")))
        self.assertIn("1.text: en has 200", self.broken(lambda item: item["text"].update(en="x" * 200)))
        self.assertIn("unknown picture 'film'", self.broken(lambda item: item.update(scene={"kind": "film"})))
        self.assertIn("number needs to", self.broken(lambda item: item.update(scene={"kind": "number", "from": 1})))
        self.assertIn("1.opens", self.broken(lambda item: item.update(opens="moon")))

    def test_a_new_screen_takes_the_first_change_of_each_part(self):
        changelog = "# Changelog\n\n## Unreleased\n\n### Themes\n\n- A `fluid`\n  background.\n- Two.\n\n### Player\n\n- Quiet.\n\n## 1.0.0\n\n### Old\n\n- No.\n"

        screen = whats_new.start("1.1.0", changelog, CODES)

        self.assertEqual([item["text"]["en"] for item in screen["highlights"]], ["A fluid background.", "Quiet."])
        self.assertIn("1.title: fr is missing", whats_new.check(screen, CODES))


if __name__ == "__main__":
    unittest.main()
