"""Apple Music ends its interface thread by draining its DispatcherQueue after XAML has shut down, and any XAML call
there crashed it: every interface timer's tick and every queued task of src/win goes through OnUiTick or TryEnqueueUi
(src/win/xaml/xaml_ending.hpp), which do nothing by then. Run with: python -m unittest test_ui_guards (in tools/)."""

import os
import re
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
WIN = os.path.join(ROOT, "src", "win")

# The guards themselves, and XamlPost, which checks XamlEnding() in its own task.
ALLOWED = {"xaml_ending.hpp", "xaml_host.cpp"}
RAW_ENQUEUE = re.compile(r"(?:\.|->)TryEnqueue\(")
RAW_TICK = re.compile(r"(?:\.|->)Tick\(\s*\[")


def sources():
    for folder, _, names in os.walk(WIN):
        for name in names:
            if name.endswith((".cpp", ".hpp")) and name not in ALLOWED:
                path = os.path.join(folder, name)
                with open(path, encoding="utf-8") as handle:
                    yield os.path.relpath(path, ROOT), handle.read()


def offences(pattern):
    found = []
    for path, text in sources():
        for number, line in enumerate(text.splitlines(), 1):
            if pattern.search(line):
                found.append(f"{path}:{number}: {line.strip()}")
    return found


class InterfaceWorkStopsWhenXamlEnds(unittest.TestCase):
    def test_queued_tasks_go_through_try_enqueue_ui(self):
        self.assertEqual(offences(RAW_ENQUEUE), [])

    def test_timer_ticks_go_through_on_ui_tick(self):
        self.assertEqual(offences(RAW_TICK), [])

    def test_the_guards_are_used(self):
        uses = sum(text.count("TryEnqueueUi(") + text.count("OnUiTick(") for _, text in sources())
        self.assertGreater(uses, 40)


class NothingOfAThreadOutlivesItsXaml(unittest.TestCase):
    def test_no_winrt_object_is_released_as_a_thread_ends(self):
        # The mini player's thread ends after its XAML: what it keeps for its life is made with new, never destroyed.
        kept = re.compile(r"thread_local (?!auto&|\w+& )[^;=]*\b(?:comp|xaml|media|controls|winrt)::")
        self.assertEqual(offences(kept), [])


class NothingWaitsForAReadingThatFailed(unittest.TestCase):
    def test_a_failed_reading_of_an_image_is_told(self):
        # A completion that throws tells nobody: the colours of the artwork stayed those of the song before.
        outside, completions = [], 0
        for path, text in sources():
            if "GetPixelsAsync()" not in text:
                continue
            for found in re.finditer(r"\.Completed\(\[[^{}]*?AsyncStatus \w+\)\s*\{", text):
                completions += 1
                if not body_at(text, found.end()).lstrip().startswith("try {"):
                    outside.append(f"{path}:{line_of(text, found.start())}")
        self.assertEqual(outside, [])
        self.assertGreaterEqual(completions, 4)


class NoPassInsideALayout(unittest.TestCase):
    def test_a_new_page_is_themed_after_its_layout(self):
        # WinUI ends the process at the 250th step of a layout, LayoutUpdated included, and Apple's own pages reach the
        # 249th: a pass there, which writes sizes, crashed Apple Music.
        text = dict((os.path.basename(path), text) for path, text in sources())["xaml_backend.cpp"]
        handler = body_at(text, text.index("{", text.index("void XamlTreeBackend::OnPageLayout()")) + 1)
        self.assertNotIn("ApplyPass(", handler)
        self.assertIn("CompositionTarget::Rendering(", handler)


class ElementsAmpifyMadeAreHeldStrongly(unittest.TestCase):
    """Inside Apple Music, a weak reference to a XAML object Ampify made never resolves."""

    def test_the_row_of_the_players_buttons(self):
        # In the mini player that row is Ampify's own panel.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_detail.hpp"]
        self.assertRegex(text, r"HeldElement<controls::StackPanel> playerRow;")

    def test_what_the_renderer_builds(self):
        found = [line for line in offences(re.compile(r"make_weak\(")) if "ui_renderer" in line]
        self.assertEqual(found, [])

    def test_a_decor_takes_all_it_was_given_with_it(self):
        # Its transforms and storyboards stayed for the session, and a new decor at the same address took them over.
        texts = dict((os.path.basename(path), text) for path, text in sources())
        snapshot = texts["xaml_snapshot.cpp"]
        sweep = body_at(snapshot, snapshot.index("void XamlTreeBackend::SweepGone("))
        self.assertIn("ForgetDecor(entry.second.imageId);", sweep)
        decor = texts["xaml_decor.cpp"]
        self.assertIn("ForgetElement(imageId);", body_at(decor, decor.index("void XamlTreeBackend::ForgetDecor(")))


if __name__ == "__main__":
    unittest.main()
