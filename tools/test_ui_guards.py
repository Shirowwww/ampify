"""Rules of the interface code of src/win that no test can run without Apple Music.
Apple Music ends its interface thread by draining its DispatcherQueue after XAML has shut down, and any XAML call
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


def body_at(text, start):
    """The code between the brace that ends at `start` and the one that closes it."""
    depth, end = 1, start
    while depth:
        depth += {"{": 1, "}": -1}.get(text[end], 0)
        end += 1
    return text[start:end - 1]


def line_of(text, position):
    return text.count("\n", 0, position) + 1


class ImagesOfOtherSitesAreDownloadedByAmpify(unittest.TestCase):
    def test_the_renderer_hands_no_other_site_to_the_loader_of_windows(self):
        # BitmapImage follows a redirect to any site: an element could send out what it knows through a host it declares.
        with open(os.path.join(WIN, "ui", "ui_renderer_attributes.cpp"), encoding="utf-8") as handle:
            text = handle.read()
        loads = re.findall(r".*BitmapImage\(ImageUri\(.*", text)
        self.assertEqual(len(loads), 1)
        self.assertIn("remote ? media::Imaging::BitmapImage() :", loads[0])
        with open(os.path.join(WIN, "ui", "ui_image_load.cpp"), encoding="utf-8") as handle:
            self.assertIn("filter.AllowAutoRedirect(false);", handle.read())

    def test_a_picture_is_asked_for_by_name_and_read_up_to_its_limit(self):
        # Wikimedia among others refuses a request without a User-Agent, and an answer may not say how long it is.
        with open(os.path.join(WIN, "ui", "ui_image_load.cpp"), encoding="utf-8") as handle:
            text = handle.read()
        self.assertIn("UserAgent().TryParseAdd(", text)
        self.assertNotIn("ReadAsBufferAsync", text)

    def test_the_marketplaces_previews_follow_their_catalog(self):
        # A catalog of GitHub releases redirects its previews; ampify market --json already kept them to its hosts.
        with open(os.path.join(WIN, "ui", "ui_renderer_attributes.cpp"), encoding="utf-8") as handle:
            self.assertIn("ampify::IsRemoteImage(source) && !ampify::IsFirstParty(m_elementId)", handle.read())

    def test_no_picture_is_given_from_memory(self):
        # Windows decodes a picture again when its element changes size, and has nothing left to read then: the previews
        # of the Marketplace were gone at the page's second layout.
        self.assertEqual(offences(re.compile(r"(?:\.|->)SetSource(?:Async)?\(")), [])


class TheServiceStartsWithoutXaml(unittest.TestCase):
    def test_what_it_keeps_makes_no_control(self):
        # UiService::Shared is built on the kernel's thread, before Apple Music's interface: a member of a XAML type
        # without {nullptr} creates the control there, and Apple Music closes at start.
        with open(os.path.join(WIN, "ui", "ui_service_detail.hpp"), encoding="utf-8") as handle:
            text = handle.read()
        self.assertEqual(re.findall(r"(?m)^    (?:controls|xaml|media|shapes|dispatching)::[\w:]+ \w+(?:, \w+)*;.*$", text), [])


class InterfaceWorkStopsWhenXamlEnds(unittest.TestCase):
    def test_queued_tasks_go_through_try_enqueue_ui(self):
        self.assertEqual(offences(RAW_ENQUEUE), [])

    def test_timer_ticks_go_through_on_ui_tick(self):
        self.assertEqual(offences(RAW_TICK), [])

    def test_no_task_ends_apple_music_before_its_guard_catches(self):
        # OnUiTick and TryEnqueueUi catch what their work throws, but a lambda marked noexcept ends the process first:
        # such a lambda has its own try, or calls only what cannot throw.
        texts = [text for _, text in sources()]
        calm = {"if", "for", "while", "switch", "lock", "expired", "now", "find", "end", "get", "reset"}
        for text in texts:
            calm.update(re.findall(r"\b(\w+)\([^;{}]*?\)\s*(?:const\s*)?noexcept", text))
        found = []
        for path, text in sources():
            for guard in re.finditer(r"(?:OnUiTick|TryEnqueueUi)\(", text):
                opening = re.compile(r"\)\s*(?:mutable\s*)?(noexcept\s*)?\{").search(text, guard.end())
                if not opening or not opening.group(1):
                    continue
                body = body_at(text, opening.end())
                calls = set(re.findall(r"\b(\w+)\(", body)) - calm
                if calls and "try {" not in body:
                    found.append(f"{path}:{line_of(text, guard.start())}: {', '.join(sorted(calls))}")
        self.assertEqual(found, [])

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


class AWaitHasAnEnd(unittest.TestCase):
    def test_the_players_row_is_found_before_its_tries_start_again(self):
        # Counted from zero with the row but no place for the buttons yet, the tries never ended: two looks a second.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_player.cpp"]
        body = body_at(text, text.index("void FollowPlayerRow("))
        self.assertGreater(body.index("playerTries = 0"), body.index("has no display yet"))


class AResetIsTheLastWord(unittest.TestCase):
    def test_a_slider_at_rest_writes_nothing_after_a_reset(self):
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_mods.cpp"]
        slider = body_at(text, text.index("xaml::FrameworkElement SettingSlider("))
        self.assertIn("pending->extract(key)", slider)  # at rest, only what a reset has left there
        reset = body_at(text, text.index("void ResetOne("))
        self.assertLess(reset.index("pending->erase(key);"), reset.index("ResetElementValues("))
        self.assertRegex(text, r"pending->clear\(\);\s+ResetAll\(")

    def test_a_reset_keeps_the_change_of_another_slider(self):
        # The mark was the whole card's: a slider moved just before the Reset of another setting lost its value.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_mods.cpp"]
        reset = body_at(text, text.index("void ResetOne("))
        self.assertLess(reset.index("pending->erase(key);"), reset.index("WritePending(*card.pending);"))
        self.assertLess(reset.index("WritePending(*card.pending);"), reset.index("refresh("))

    def test_the_sliders_made_after_a_reset_write_again(self):
        # They shared the mark of those it replaced: no slider of the card saved anything until the page was built again.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_mods.cpp"]
        filling = body_at(text, text.index("void FillSettings("))
        self.assertIn("card->pending = std::make_shared<PendingWrites>();", filling)

    def test_a_settings_slider_has_the_name_of_its_setting(self):
        # The name was on the panel around it, which a screen reader passes over.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_mods.cpp"]
        self.assertRegex(text, r"try_as<controls::Slider>\(\)\) automation::AutomationProperties::SetName\(part, ")


class AChoiceOutlivesItsPage(unittest.TestCase):
    def test_the_look_tab_keeps_what_waits_and_undo_out_of_the_page(self):
        # A theme that turns the window light or dark has the page built again: the next click and Undo went with it.
        texts = dict((os.path.basename(path), text) for path, text in sources())
        self.assertNotRegex(texts["look_tab.hpp"], r"SettingsChange>? m_|LookChanges m_")
        self.assertIn("theme::LookChanges lookChanges;", texts["ui_service_detail.hpp"])
        made = body_at(texts["look_tab.cpp"], texts["look_tab.cpp"].index("{", texts["look_tab.cpp"].index("m_rest(Once(")) + 1)
        self.assertLess(made.index("WriteWaiting(shared)"), made.index("BuildAside()"))


class AHeldKeyWritesOnce(unittest.TestCase):
    def test_an_arrow_of_the_order_board_is_told_once_let_go(self):
        # Each repeat of a held arrow wrote settings.txt, some thirty times a second.
        text = dict((os.path.basename(path), text) for path, text in sources())["order_board.cpp"]
        self.assertNotIn("m_moved(", body_at(text, text.index("{", text.index("bool OrderBoard::Key(")) + 1))
        self.assertIn("m_moved(", body_at(text, text.index("{", text.index("void OrderBoard::Settle(")) + 1))
        for event in ("UIElement::KeyUpEvent()", "button.LostFocus("):
            self.assertIn("board.Settle();", text[text.index(event):][:400])


class AnAppPageStaysOverApples(unittest.TestCase):
    def test_the_sidebar_is_cleared_before_its_clicks_are_watched(self):
        # Clearing it lets out the ItemInvoked of a click on the page already open, which closed the page just opened.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_page_cover.cpp"]
        cover = body_at(text, text.index("{", text.index("void CoverApplePage(")) + 1)
        self.assertLess(cover.index("ClearSidebarSelection(owner, sidebar);"), cover.index("sidebar.ItemInvoked("))

    def test_the_sidebar_stays_cleared_once_built_again(self):
        # Apple Music lights its page's entry again at the song changes that build its sidebar again.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_page_cover.cpp"]
        again = body_at(text, text.index("{", text.index("if (frame == context.coveredFrame) {")) + 1)
        self.assertIn("ClearSidebarSelection(owner, context.coveredSidebar);", again)

    def test_an_entry_lit_under_ampifys_page_goes_out_at_once(self):
        # Left to the next pass, it stayed lit 0.4 to 0.9 s at each of those songs.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_service_page_cover.cpp"]
        watch = body_at(text, text.index("{", text.index("void WatchCoveredEntry(")) + 1)
        self.assertIn("PutOutCoveredEntry(", watch)
        put_out = body_at(text, text.index("{", text.index("void PutOutCoveredEntry(")) + 1)
        self.assertLess(put_out.index("!= owner->coveredEntry) return;"), put_out.index("ClearSidebarSelection("))

    def test_the_sidebar_stays_open_when_apple_lights_its_entry(self):
        # WinUI folds a pane over the page once an entry is selected: the sidebar closed as it opened on Ampify's pages.
        # Opened again from the property alone, it stayed squashed, and opened and closed without end.
        files = dict((os.path.basename(path), text) for path, text in sources())
        cover = files["ui_service_page_cover.cpp"]
        watch = body_at(cover, cover.index("{", cover.index("void WatchCoveredEntry(")) + 1)
        self.assertIn("coveredPane->EntrySelected(", watch)
        self.assertIn("pane->Release()", body_at(cover, cover.index("{", cover.index("void UncoverApplePage(")) + 1))
        hold = files["pane_hold.cpp"]
        self.assertIn("args.Cancel(true)", body_at(hold, hold.index("{", hold.index("void PaneHold::Listen(")) + 1))
        selected = body_at(hold, hold.index("{", hold.index("void PaneHold::EntrySelected(")) + 1)
        self.assertLess(selected.index("m_spent) {"), selected.index("m_held = true"))


class AControlInACardKeepsItsTap(unittest.TestCase):
    def test_every_control_keeps_its_tap_from_its_card(self):
        # "Play next" on a line of Play history also opened the song's album: the tap went up to the clickable card.
        text = dict((os.path.basename(path), text) for path, text in sources())["ui_renderer_build.cpp"]
        for maker in ("Button", "Toggle", "Slider", "TextField", "Dropdown", "Checkbox"):
            start = text.index("XamlRenderer::Makers::%s(" % maker)
            self.assertIn("KeepTap(", body_at(text, text.index("{", start) + 1), maker)


class AMovedSidebarKeepsItsPageAndItsEntries(unittest.TestCase):
    """WinUI follows the selected entry by its position, and empties the groups inside a moved one."""

    def body(self, name):
        text = dict((os.path.basename(path), text) for path, text in sources())["xaml_order.cpp"]
        return body_at(text, text.index("{", text.index(name)) + 1)

    def test_the_selection_is_off_while_an_entry_moves(self):
        # Left on, it went to the entry that took the position: Radio lit up under the Albums page.
        move = self.body("MoveMenuItem(const controls::NavigationView& navigation,")
        self.assertLess(move.index("navigation.SelectedItem(nullptr)"), move.index("items.RemoveAt("))
        last_step = re.search(r"RefillInnerGroups\(navigation, .*?\}, \[navigation\] \{(.*?)\}\);",
                              self.body("void RefillGroupsAfterMove("), re.S)
        self.assertIn("GiveSelectionBack(navigation);", last_step.group(1))

    def test_the_selection_comes_back_without_a_navigation(self):
        # Set as it is, Apple Music read its page again at each song and closed the page of Ampify over it.
        found = offences(re.compile(r"\b(navigation|sidebar)\.SelectedItem\((?!nullptr\))[^)]"))
        self.assertEqual(["sidebar_selection.cpp" in line for line in found], [True], found)
        text = dict((os.path.basename(path), text) for path, text in sources())["sidebar_selection.cpp"]
        body = body_at(text, text.index("{", text.index("void SelectWithoutNavigating(")) + 1)
        self.assertLess(body.index("args.Cancel(true)"), body.index("sidebar.SelectedItem(item)"))

    def test_a_round_cut_short_leaves_its_groups_to_the_next(self):
        # Two moves in a row, as at most starts: the second took the groups the first had closed for the user's own
        # choice, and Library and Playlists stayed closed.
        refill = self.body("void RefillGroupsAfterMove(")
        self.assertLess(refill.index("++Round().turn;"), refill.index("if (Round().waiting) return;"))
        self.assertNotIn("ExpandAll(", refill)
        self.assertIn("Round().toOpen.insert(key)", self.body("void CloseForNow("))
        self.assertIn("Round().toOpen.contains(", self.body("void OpenAgain("))
        self.assertIn("if (turn == Round().turn) step();", self.body("void NextInRound("))

    def test_a_closed_group_is_filled_when_it_opens(self):
        # Library moved while closed opened on its pinned items' title alone.
        self.assertIn("RefillClosedGroupsOnceOpened(navigation);", self.body("void RefillGroupsAfterMove("))

    def test_a_group_moved_in_a_folded_pane_opens_with_it(self):
        # WinUI marks the item of each group it closes with the pane. The move gave Playlists another item, without the
        # mark: Playlists stayed closed at one start in two in a narrow window made wide.
        move = self.body("MoveMenuItem(const controls::NavigationView& navigation,")
        self.assertLess(move.index("KeepFoldedMarks(navigation);"), move.index("items.RemoveAt("))
        give = self.body("void GiveFoldedGroupsBack(")
        self.assertLess(give.index("mark->second.IsExpanded()"), give.index("group.IsExpanded(open)"))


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
        self.assertIn("DecorImage& held) { LetGoOfDecor(held); }", texts["xaml_backend.hpp"])
        decor = texts["xaml_decor.cpp"]
        self.assertIn("ForgetDecor(held.imageId);", body_at(decor, decor.index("void XamlTreeBackend::LetGoOfDecor(")))
        self.assertIn("m_tables.Forget(imageId);", body_at(decor, decor.index("void XamlTreeBackend::ForgetDecor(")))


class EachPermissionIsSaidInWords(unittest.TestCase):
    def test_the_marketplace_names_what_the_kernel_knows(self):
        # A permission missing from this table showed as "audio.mix" on the card that asks for it.
        kernel = open(os.path.join(ROOT, "src/core/extensions/permissions.hpp"), encoding="utf-8").read()
        names = set(re.findall(r'\{"([a-z.]+)", "', kernel))
        page = open(os.path.join(ROOT, "apps/marketplace/main.js"), encoding="utf-8").read()
        table = page[page.index("const PERMISSIONS = {"):page.index("const permissionTexts")]
        languages = re.findall(r"\n  (\w\w): \{\n(.*?)\n  \},", table, re.S)
        self.assertGreater(len(names), 25)
        self.assertGreater(len(languages), 8)
        for language, texts in languages:
            said = set(re.findall(r'^    "?([a-z.]+)"?: "', texts, re.M))
            self.assertEqual(sorted(names - said), [], language)


if __name__ == "__main__":
    unittest.main()
