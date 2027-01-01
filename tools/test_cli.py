"""End-to-end tests of the `ampify` command line: the real binary, a temporary kit, and local archives.

    AMPIFY_BIN=build/ampify python3 -m unittest discover -s tools -p "test_cli.py" -v

self.ampify() runs a command inside one `ampify_tests --serve-cli` kept for the whole file, when it lies next to ampify:
starting a program for each took most of the time. self.program() starts ampify itself, where the start is what is tested.

Downloads are local: catalogues point at file:// archives. A remote catalogue is refused unless it is https.
"""

import atexit
import ctypes
import functools
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zipfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import pack  # noqa: E402

Ampify = os.environ.get("AMPIFY_BIN") or os.path.join(ROOT, "build", "ampify")
with open(os.path.join(ROOT, "facts", "apple.json"), encoding="utf-8") as _facts:
    APPLE = json.load(_facts)
with open(os.path.join(ROOT, "facts", "release.json"), encoding="utf-8") as _facts:
    RELEASE = json.load(_facts)
TIMEOUT_SECONDS = 300  # only ends a hang: an antivirus at work may hold every new process for half a minute
APP_ID = f"{APPLE['package']['name']}_{APPLE['package']['publisherId']}!{APPLE['package']['appId']}"


def file_url(path):
    text = path.replace("\\", "/")
    if len(text) > 1 and text[1] == ":":
        return "file:///" + text
    return "file://" + text


def read_json(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def sha256_of(path):
    with open(path, "rb") as handle:
        return hashlib.sha256(handle.read()).hexdigest()


class ProcessEntry(ctypes.Structure):
    """PROCESSENTRY32W of tlhelp32.h."""
    _fields_ = [("size", ctypes.c_uint32), ("usage", ctypes.c_uint32), ("process", ctypes.c_uint32),
                ("heap", ctypes.c_size_t), ("module", ctypes.c_uint32), ("threads", ctypes.c_uint32),
                ("parent", ctypes.c_uint32), ("priority", ctypes.c_int32), ("flags", ctypes.c_uint32),
                ("name", ctypes.c_wchar * 260)]


def apple_music_running():
    if os.name != "nt":
        return False
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)  # tasklist takes seconds on a busy PC
    kernel.CreateToolhelp32Snapshot.restype = ctypes.c_void_p
    snapshot = ctypes.c_void_p(kernel.CreateToolhelp32Snapshot(0x2, 0))  # TH32CS_SNAPPROCESS
    entry = ProcessEntry(size=ctypes.sizeof(ProcessEntry))
    names = set()
    more = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
    while more:
        names.add(entry.name)
        more = kernel.Process32NextW(snapshot, ctypes.byref(entry))
    kernel.CloseHandle(snapshot)
    if not names:
        raise OSError("Windows gave no list of processes")
    return bool(names & {"AppleMusic.exe", "AMPLibraryAgent.exe"})


def needs_apple_music_closed(test):
    """The update ends Apple Music's agent, and refuses to install while Apple Music is open."""
    @functools.wraps(test)
    def run(self):
        if apple_music_running():
            self.skipTest("Apple Music runs here")
        test(self)
    return run


class CommandServer:
    """`ampify_tests --serve-cli` (tests/cli/cli_server.hpp), started at the first command."""

    program = os.path.join(os.path.dirname(os.path.abspath(Ampify)), "ampify_tests" + (".exe" if os.name == "nt" else ""))
    process = None

    @classmethod
    def run(cls, arguments, input_text, folder, environment, timeout):
        if cls.process is None:
            cls.process = subprocess.Popen([cls.program, "--serve-cli"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            atexit.register(cls.stop)
        request = {"arguments": arguments, "input": input_text, "folder": folder, "environment": environment}
        late = threading.Timer(timeout, cls.process.kill)
        late.start()
        try:
            cls.process.stdin.write(json.dumps(request).encode() + b"\n")
            cls.process.stdin.flush()
            line = cls.process.stdout.readline()
        except OSError:
            line = b""
        finally:
            late.cancel()
        if not line:
            code = cls.stop()
            raise AssertionError(f"ampify {' '.join(arguments)} ended the program that ran it (code {code:#x})")
        answer = json.loads(line)
        return subprocess.CompletedProcess(arguments, answer["code"], answer["out"], answer["err"])

    @classmethod
    def stop(cls):
        process, cls.process = cls.process, None
        if process is None:
            return 0
        with process:
            process.stdin.close()
            return process.wait()


class Following:
    """`ampify watch`, `dev` or `logs --follow` at work, read as it writes. It ends by itself after some minutes."""

    def __init__(self, *command):
        self.lines = []
        self.process = subprocess.Popen(
            [Ampify, *command, "--interval", "100", "--max-cycles", "3000"],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
        self.reader = threading.Thread(target=lambda: self.lines.extend(iter(self.process.stdout.readline, "")))
        self.reader.start()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.kill()
        self.process.wait()
        self.reader.join()
        self.process.stdout.close()

    def wait_for(self, text, seconds=TIMEOUT_SECONDS):
        until = time.monotonic() + seconds
        while not any(text in line for line in list(self.lines)):
            if time.monotonic() > until or self.process.poll() is not None:
                raise AssertionError(f"{text!r} never came: {self.lines}")
            time.sleep(0.01)


@unittest.skipUnless(os.path.exists(Ampify), "build ampify first (cmake --build build), or set AMPIFY_BIN")
class AmpifyTestCase(unittest.TestCase):
    def setUp(self):
        # The installed copy turns the automatic start on with apply: it would change the PC, not a test folder.
        installed = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "Ampify")
        if os.name == "nt" and os.path.normcase(os.path.dirname(os.path.abspath(Ampify))) == os.path.normcase(installed):
            self.skipTest("AMPIFY_BIN is the installed copy: point it at a build folder")
        self.tmp = tempfile.mkdtemp(prefix="ampify-e2e-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.kit = os.path.join(self.tmp, "kit")
        self.packages = os.path.join(self.tmp, "packages")
        os.makedirs(self.packages)

    def ampify(self, *args, input_text="", cwd=None, timeout=TIMEOUT_SECONDS, kit=None, environment=None):
        if not os.path.exists(CommandServer.program):
            return self.program(*args, input_text=input_text, cwd=cwd, timeout=timeout, kit=kit, environment=environment)
        return CommandServer.run(["--kit-dir", kit or self.kit, *args], input_text, cwd or self.tmp, environment or {},
                                 timeout)

    def program(self, *args, input_text="", cwd=None, timeout=TIMEOUT_SECONDS, kit=None, environment=None):
        command = [Ampify, "--kit-dir", kit or self.kit] + list(args)
        return subprocess.run(
            command, input=input_text, capture_output=True, text=True, encoding="utf-8",
            cwd=cwd or self.tmp, timeout=timeout, env={**os.environ, **(environment or {})},
        )

    def write_element(self, name, kind, version="1.0.0", files=None, permissions=None, folder_name=None):
        """Writes an element folder in the test area and returns its path."""
        folder = os.path.join(self.tmp, "src", folder_name or name)
        os.makedirs(folder, exist_ok=True)
        manifest = {
            "id": name,
            "name": name.title(),
            "version": version,
            "kind": kind,
            "author": "Shirowwww",
            "description": f"Test element {name}.",
            "kitApi": "1.0",
        }
        if kind in ("extension", "app"):
            manifest["main"] = "main.js"
            files = {"main.js": 'Ampify.log("ok");\n', **(files or {})}
        if kind == "theme":
            manifest["colors"] = "colors.ini"
            manifest["defaultScheme"] = "Dark"
            files = {"colors.ini": "[Dark]\naccent = FA2D48\n", **(files or {})}
        if kind == "snippet":
            manifest["resources"] = "resources.xaml"
            files = {"resources.xaml": "<ResourceDictionary/>\n", **(files or {})}
        if permissions:
            manifest["permissions"] = permissions
        with open(os.path.join(folder, "manifest.json"), "w", encoding="utf-8") as handle:
            json.dump(manifest, handle)
        for relative, text in (files or {}).items():
            with open(os.path.join(folder, relative), "w", encoding="utf-8") as handle:
                handle.write(text)
        return folder

    def package(self, folder):
        """Packs an element folder into the test area. Returns (archive path, sha256)."""
        archive = os.path.join(self.packages, os.path.basename(folder) + "-" + str(time.monotonic_ns()) + ".zip")
        result = pack.pack(folder, archive)
        return archive, result["sha256"]

    def write_catalog(self, entries, name="catalog.json"):
        path = os.path.join(self.tmp, name)
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({"catalogVersion": 1, "extensions": entries}, handle, ensure_ascii=False)
        return path

    def entry_for(self, folder, url=None, sha=None):
        manifest = read_json(os.path.join(folder, "manifest.json"))
        archive, digest = self.package(folder)
        entry = pack.catalog_entry(manifest, url or file_url(archive), sha or digest, translated=True)
        return entry, archive

    def catalog_option(self, path):
        return ["--catalog", path]

    def write_settings(self, *lines):
        """The settings a test starts from, without running `ampify config` for each."""
        os.makedirs(self.kit, exist_ok=True)
        with open(os.path.join(self.kit, "settings.txt"), "w", encoding="utf-8") as handle:
            handle.write("\n".join(lines) + "\n")

    def settings_text(self):
        path = os.path.join(self.kit, "settings.txt")
        if not os.path.exists(path):
            return ""
        with open(path, encoding="utf-8") as handle:
            return handle.read()

    def read(self, *parts):
        with open(os.path.join(self.kit, *parts), encoding="utf-8") as handle:
            return handle.read()


class Basics(AmpifyTestCase):
    def test_a_temporary_folder_that_is_gone_is_said_instead_of_a_crash(self):
        gone = os.path.join(self.tmp, "gone")
        env = dict(os.environ, TEMP=gone, TMP=gone, TMPDIR=gone)
        result = subprocess.run([Ampify, "--kit-dir", self.kit, "doctor"], capture_output=True, text=True,
                                encoding="utf-8", env=env, timeout=TIMEOUT_SECONDS)
        self.assertEqual(result.returncode, 1)
        self.assertIn("gone", result.stderr)

    def test_help_lists_the_names_that_path_takes(self):
        help_text = self.ampify("help").stdout
        listed = re.search(r"one path only: (.*?)\n  list ", help_text, re.S).group(1)
        refused = self.ampify("path", "nope").stderr
        taken = re.search(r"unknown name for path: nope \((.*?)\)", refused).group(1)
        self.assertEqual(re.findall(r"\w+", re.sub(r"\([^)]*\)", "", listed)), taken.split(", "))

    def test_help_lists_the_commands_that_chain(self):
        with open(os.path.join(ROOT, "src", "cli", "commands.cpp"), encoding="utf-8") as handle:
            chaining = re.findall(r'\{"([a-z]+)", \w+, [^}]*\bkChain\b', handle.read())
        help_text = self.ampify("help").stdout
        listed = re.search(r"stops at the first failure\):(.*?)\n\n", help_text, re.S).group(1)
        self.assertEqual(sorted(re.findall(r"\w+", listed)), sorted(chaining))

    def test_version_help_and_an_unknown_command(self):
        result = self.program("version")
        self.assertEqual(result.returncode, 0)
        self.assertIn("ampify ", result.stdout)
        help_text = self.ampify("help")
        self.assertEqual(help_text.returncode, 0)
        self.assertIn("Usage: ampify [options]", help_text.stdout)
        self.assertIn("install <id> [--yes]         installs from the catalog", help_text.stdout)
        self.assertNotIn("config language", help_text.stdout)
        unknown = self.program("nope")
        self.assertEqual(unknown.returncode, 2)
        self.assertIn("ampify: unknown command: nope", unknown.stderr)
        self.assertIn("Help: ampify help", unknown.stderr)

    def test_help_of_one_command_shows_its_lines_only(self):
        result = self.ampify("help", "install")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("install <id> [--yes]", result.stdout)
        self.assertNotIn("doctor", result.stdout)
        option = self.ampify("theme", "--help")
        self.assertIn("theme    check <folder>", option.stdout)
        self.assertIn("--scheme", option.stdout)
        self.assertEqual(self.ampify("help", "nothing-like-this").returncode, 2)

    def test_docs_cli_lists_every_command_of_help(self):
        with open(os.path.join(ROOT, "docs", "cli.md"), encoding="utf-8") as handle:
            docs = handle.read()
        missing = []
        for line in self.ampify("help").stdout.split("Options")[0].splitlines():
            if not re.match(r"  \S", line) or line.strip().startswith("ampify "):
                continue
            words = []
            for word in re.split(r"\s+", re.split(r"\s{2,}", line.strip())[0]):
                if not re.fullmatch(r"[a-z][a-z-]*", word):
                    break
                words.append(word)
            if words and "ampify " + " ".join(words) not in docs:
                missing.append(" ".join(words))
        self.assertEqual(missing, [], "commands of `ampify help` missing from docs/cli.md")

    def test_unknown_option_is_refused(self):
        command = [Ampify, "--frobnicate", "list"]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)

    def test_path_names_the_kit(self):
        result = self.ampify("path")
        self.assertEqual(result.returncode, 0)
        self.assertIn("Ampify folder", result.stdout)
        self.assertIn(APP_ID, result.stdout)

    def test_config_reads_writes_and_checks_values(self):
        self.assertEqual(self.ampify("config", "theme.parts.colors", "off").returncode, 0)
        self.assertIn("theme.parts.colors = 0", self.settings_text())
        self.assertEqual(self.ampify("config", "theme.parts.colors").stdout.strip(), "0")
        self.assertEqual(self.ampify("config", "theme.parts.colors", "yes").returncode, 0)
        self.assertIn("theme.parts.colors = 1", self.settings_text())

        self.assertEqual(self.ampify("config", "theme.parts.colors", "maybe").returncode, 1)
        self.assertEqual(self.ampify("config", "theme.active", "Pas Bon").returncode, 1)
        self.assertEqual(self.ampify("config", "catalog.url", "http://example.com/c.json").returncode, 1)
        self.assertEqual(self.ampify("config", "unknown.key").returncode, 1)
        two_lines = self.ampify("config", "extensions.demo.greeting", "a\nb")
        self.assertEqual(two_lines.returncode, 1)
        self.assertIn("one line", two_lines.stderr)
        self.assertNotIn("greeting", self.settings_text())

        self.assertEqual(self.ampify("config", "kit_update", "weekly").returncode, 1)
        self.assertEqual(self.ampify("config", "kit_update", "off").returncode, 0)
        self.assertIn("kit_update = off", self.settings_text())
        self.assertIn("kit_update = off", self.ampify("config").stdout)

    def test_auto_update_follows_kit_update_and_never_touches_a_build_folder(self):
        self.write_settings("kit_update = off")
        result = self.ampify("update", "--auto")
        self.assertEqual(result.returncode, 0)
        self.assertIn("kit_update = off", result.stdout)

        self.write_settings("kit_update = auto")
        result = self.ampify("update", "--auto")
        self.assertEqual(result.returncode, 0)
        self.assertIn("Not the installed copy", result.stdout)

    def test_commands_at_the_same_time_keep_each_other_s_settings(self):
        self.write_settings("extensions.demo.kept = yes")
        command = [Ampify, "--kit-dir", self.kit, "config"]
        running = [subprocess.Popen(command + [f"extensions.demo.k{i}", str(i)], stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT) for i in range(12)]
        codes = [(process.communicate(timeout=TIMEOUT_SECONDS), process.returncode)[1] for process in running]
        self.assertEqual(codes, [0] * len(running))
        with open(os.path.join(self.kit, "settings.txt"), encoding="utf-8") as file:
            lines = file.read().splitlines()
        self.assertIn("extensions.demo.kept = yes", lines)
        missing = [i for i in range(len(running)) if f"extensions.demo.k{i} = {i}" not in lines]
        self.assertEqual(missing, [])


class Services(AmpifyTestCase):
    def test_turning_the_remote_on_creates_a_token(self):
        result = self.ampify("config", "remote.enabled", "1")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Remote control token created", result.stdout)
        self.assertRegex(self.settings_text(), r"(?m)^remote\.token = [A-Za-z0-9_-]{40}$")
        self.assertEqual(self.ampify("config", "remote.token", "short").returncode, 1)
        self.assertEqual(self.ampify("config", "remote.port", "80").returncode, 1)
        self.assertEqual(self.ampify("config", "remote.port", "8974").returncode, 0)

    def test_gain_ceiling_and_schedule_are_checked_as_the_kernel_reads_them(self):
        for key, value in (("audio.maxGainDb", "banana"), ("audio.maxGainDb", "13"), ("audio.maxGainDb", ""),
                           ("theme.schedule", "7h=Light")):
            self.assertEqual(self.ampify("config", key, value).returncode, 1, key + " " + value)
        for key, value in (("audio.maxGainDb", "4.5"), ("audio.maxGainDb", "0"), ("theme.schedule", ""),
                           ("theme.schedule", "07:00=Light;19:30=Dark")):
            self.assertEqual(self.ampify("config", key, value).returncode, 0, key + " " + value)

    def test_midi_map_is_checked(self):
        self.assertEqual(self.ampify("config", "midi.map", "note:60=next;cc:7=gain").returncode, 0)
        result = self.ampify("config", "midi.map", "note:60=volume")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown action", result.stderr)

    def test_examples_of_the_services_run_in_the_engine(self):
        expected = {
            "discord-presence": "player (read)",
            "scrobbler": "storage (read)",
        }
        for name, text in expected.items():
            folder = os.path.join(ROOT, "examples", name)
            result = self.ampify("test", folder)
            self.assertEqual(result.returncode, 0, name + "\n" + result.stdout + result.stderr)
            self.assertIn(text, result.stdout, name)
            self.assertIn("loaded and run without error", result.stdout, name)


class Authoring(AmpifyTestCase):
    @unittest.skipUnless(os.name == "nt", "Windows gives these names to devices")
    def test_validate_refuses_a_device_name_instead_of_waiting_for_the_keyboard(self):
        try:
            result = subprocess.run([Ampify, "--kit-dir", self.kit, "validate", "CON"], stdin=subprocess.DEVNULL,
                                    capture_output=True, text=True, encoding="utf-8", cwd=self.tmp, timeout=30,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
        except subprocess.TimeoutExpired:
            self.fail("ampify validate CON waits for ever")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not found: CON", result.stderr)

    def test_validate_reports_every_problem_of_the_folder(self):
        folder = self.write_element("broken", "extension")
        os.remove(os.path.join(folder, "main.js"))
        manifest_path = os.path.join(folder, "manifest.json")
        manifest = read_json(manifest_path)
        manifest["translations"] = {"sv": {"name": "Glöd", "description": "Ett prov."}}
        with open(manifest_path, "w", encoding="utf-8") as handle:
            json.dump(manifest, handle)
        result = self.ampify("validate", folder)
        self.assertEqual(result.returncode, 1)
        self.assertIn("main: file missing from the folder: main.js", result.stderr)
        self.assertIn("translations.sv", result.stderr)

    def test_validate_catalog_files(self):
        local = self.write_catalog([{"id": "demo"}])
        self.assertEqual(self.ampify("validate", local).returncode, 1)

    def new_element(self, kind):
        """Creates a starter with `ampify new`, checks that it is valid and returns its folder."""
        folder = os.path.join(self.tmp, "sample-" + kind)
        result = self.ampify("new", kind, "sample-" + kind)
        self.assertEqual(result.returncode, 0, result.stderr)
        check = self.ampify("validate", folder)
        self.assertEqual(check.returncode, 0, check.stderr)
        return folder

    def test_new_extension_and_app_are_valid_and_run_in_the_engine(self):
        for kind in ("extension", "app"):
            result = self.ampify("test", self.new_element(kind))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_new_theme_and_snippet_are_valid_and_read_clean_in_the_engine(self):
        # Stable names, and corners shown in XAML's order: the theme's sidebar is rounded on the content side.
        for kind, corners in (("theme", ".sidebar → CornerRadius = 0,12,12,0"),
                              ("snippet", "CornerRadius = 16,16,16,16")):
            check = self.ampify("theme", "check", self.new_element(kind))
            self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
            self.assertIn(corners, check.stdout)
        self.assertEqual(self.ampify("new", "theme", "sample-theme").returncode, 1, "the folder is already there")

    def test_files_saved_with_a_byte_order_mark_are_read(self):
        # Notepad and PowerShell 5 save UTF-8 with a mark at the start: the manifest and the CSS still read.
        self.assertEqual(self.ampify("new", "snippet", "marked", cwd=self.tmp).returncode, 0)
        folder = os.path.join(self.tmp, "marked")
        for name in ("manifest.json", "user.css"):
            path = os.path.join(folder, name)
            with open(path, encoding="utf-8") as source:
                text = source.read()
            with open(path, "w", encoding="utf-8-sig") as target:
                target.write(text)
        validate = self.ampify("validate", folder)
        self.assertEqual(validate.returncode, 0, validate.stdout + validate.stderr)
        check = self.ampify("theme", "check", folder)
        self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
        self.assertIn("CornerRadius = 16,16,16,16", check.stdout)


class SpicetifyImport(AmpifyTestCase):
    COLOR_INI = "[Nord]\nmain = 2E3440\nsidebar = 3B4252\ntext = ECEFF4\nbutton = 88C0D0\n\n[Snow]\nmain = ECEFF4\n"

    def write_spicetify_theme(self, name: str) -> str:
        folder = os.path.join(self.tmp, "spicetify", name)
        os.makedirs(folder)
        for relative, text in {"color.ini": self.COLOR_INI, "user.css": ".main-view { color: red; }\n",
                               "LICENSE": "MIT\n"}.items():
            with open(os.path.join(folder, relative), "w", encoding="utf-8") as handle:
                handle.write(text)
        return folder

    def test_import_keeps_color_ini_and_sets_spotify_css_aside(self):
        folder = self.write_spicetify_theme("Nord Theme")
        result = self.ampify("theme", "import", folder)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Theme nord-theme imported", result.stdout)
        self.assertIn("ampify theme set nord-theme --scheme Nord", result.stdout)
        self.assertIn("main = 2E3440", self.read("themes", "nord-theme", "color.ini"))
        self.assertIn(".main-view", self.read("themes", "nord-theme", "spicetify-user.css"))
        self.assertNotIn(".main-view", self.read("themes", "nord-theme", "user.css"))
        manifest = json.loads(self.read("themes", "nord-theme", "manifest.json"))
        self.assertEqual(manifest["colors"], "color.ini")
        self.assertEqual(manifest["defaultScheme"], "Nord")
        chosen = self.ampify("theme", "set", "nord-theme", "--scheme", "Snow")
        self.assertEqual(chosen.returncode, 0, chosen.stderr)

    def test_import_takes_a_zip_another_program_still_holds_open(self):
        folder = self.write_spicetify_theme("Held")
        archive = os.path.join(self.tmp, "held.zip")
        with zipfile.ZipFile(archive, "w") as packed:
            for name in os.listdir(folder):
                packed.write(os.path.join(folder, name), f"Held/{name}")
        with open(archive, "r+b"):  # as a browser finishing the download or a sync client holds it
            result = self.ampify("theme", "import", archive)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("main = 2E3440", self.read("themes", "held", "color.ini"))

    def test_import_refuses_to_replace_without_yes(self):
        folder = self.write_spicetify_theme("twice")
        self.assertEqual(self.ampify("theme", "import", folder).returncode, 0)
        self.assertEqual(self.ampify("theme", "import", folder).returncode, 1)
        self.assertEqual(self.ampify("theme", "import", folder, "--yes").returncode, 0)
        self.assertEqual(self.ampify("theme", "import", folder, "other").returncode, 0)

    def test_import_of_the_theme_itself_keeps_it(self):
        self.assertEqual(self.ampify("theme", "import", self.write_spicetify_theme("mine")).returncode, 0)
        installed = os.path.join(self.kit, "themes", "mine")
        result = self.ampify("theme", "import", installed, "--yes")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("main = 2E3440", self.read("themes", "mine", "color.ini"))

    def test_import_that_fails_keeps_the_theme_it_would_replace(self):
        self.assertEqual(self.ampify("theme", "import", self.write_spicetify_theme("kept")).returncode, 0)
        broken = os.path.join(self.tmp, "broken")
        os.makedirs(broken)
        with open(os.path.join(broken, "user.css"), "w", encoding="utf-8") as handle:
            handle.write(".main-view { color: red; }\n")
        self.assertEqual(self.ampify("theme", "import", broken, "kept", "--yes").returncode, 1)
        self.assertIn("main = 2E3440", self.read("themes", "kept", "color.ini"))
        self.assertNotIn(".import-kept", os.listdir(os.path.join(self.kit, "themes")))

    def test_import_asks_which_theme_when_a_folder_holds_several(self):
        self.write_spicetify_theme("One")
        self.write_spicetify_theme("Two")
        result = self.ampify("theme", "import", os.path.join(self.tmp, "spicetify"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("One", result.stderr)
        self.assertIn("Two", result.stderr)


class Marketplace(AmpifyTestCase):
    def setUp(self):
        super().setUp()
        self.demo_folder = self.write_element("demo", "extension", permissions=["storage"])
        self.night_folder = self.write_element("night", "theme")
        self.calm_folder = self.write_element("calm", "snippet")
        self.demo_entry, self.demo_archive = self.entry_for(self.demo_folder)
        self.night_entry, _ = self.entry_for(self.night_folder)
        self.calm_entry, _ = self.entry_for(self.calm_folder)
        self.catalog = self.write_catalog([self.demo_entry, self.night_entry, self.calm_entry])

    def install(self, name, catalog=None):
        return self.ampify("install", name, "--yes", *self.catalog_option(catalog or self.catalog))

    def test_two_installs_of_one_element_at_once_do_not_break_each_other(self):
        command = [Ampify, "--kit-dir", self.kit, "install", "demo", "--yes", *self.catalog_option(self.catalog)]
        running = [subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
                   for _ in range(6)]
        ended = [(process.communicate(timeout=TIMEOUT_SECONDS)[0], process.returncode) for process in running]
        self.assertIn(0, [code for _, code in ended])
        for output, code in ended:  # it had its turn, or it says who has it
            self.assertTrue(code == 0 or "another ampify is installing demo" in output, output)
        self.assertEqual(os.listdir(os.path.join(self.kit, "extensions")), ["demo"])

    def test_market_lists_the_catalog(self):
        result = self.ampify("market", *self.catalog_option(self.catalog))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("demo", result.stdout)
        self.assertIn("not installed", result.stdout)

    def market_json(self, catalog):
        result = self.ampify("market", "--json", *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(result.stdout)

    def test_a_local_catalog_and_its_archives_are_read_from_an_address_with_escapes(self):
        folder = os.path.join(self.tmp, "my catalog")
        os.makedirs(folder)
        address = file_url(os.path.join(folder, "spaced.zip")).replace(" ", "%20")
        entry, archive = self.entry_for(self.write_element("spaced", "extension"), address)
        shutil.move(archive, os.path.join(folder, "spaced.zip"))
        path = self.write_catalog([entry], name=os.path.join("my catalog", "catalog.json"))
        result = self.ampify("install", "spaced", "--yes", "--catalog", file_url(path).replace(" ", "%20"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "spaced", "main.js")))

    def test_market_json_lists_the_elements_new_since_an_earlier_reading_until_seen(self):
        os.makedirs(self.kit, exist_ok=True)  # state.txt goes in the kit, which a real install always has
        first = self.write_catalog([self.demo_entry, self.night_entry], name="first.json")
        self.assertEqual(self.market_json(first)["new"], [], "the first reading marks nothing new")
        self.assertEqual(self.market_json(self.catalog)["new"], ["calm"])
        self.assertEqual(self.market_json(self.catalog)["new"], ["calm"], "still new until opened")

        seen = self.ampify("market", "seen", "calm")
        self.assertEqual(seen.returncode, 0, seen.stderr)
        self.assertEqual(self.market_json(self.catalog)["new"], [])

    def test_market_json_gives_the_tags_preview_and_translations_of_a_theme(self):
        translations = {"fr": {"name": "Lueur", "description": "Un thème de test."}}
        folder = self.write_element("glow", "theme", files={"preview.png": "png"})
        manifest_path = os.path.join(folder, "manifest.json")
        manifest = read_json(manifest_path)
        manifest.update(tags=["dark", "glass"], preview="preview.png", translations=translations)
        with open(manifest_path, "w", encoding="utf-8") as handle:
            json.dump(manifest, handle)
        entry, _ = self.entry_for(folder)
        catalog = self.write_catalog([entry, self.night_entry])
        self.assertEqual(self.install("glow", catalog).returncode, 0)
        self.assertEqual(self.install("night", catalog).returncode, 0)

        state = self.market_json(catalog)
        installed = {item["id"]: item for item in state["installed"]}
        listed = {item["id"]: item for item in state["catalog"]}
        self.assertEqual(installed["glow"]["tags"], ["dark", "glass"])
        expected = os.path.join(self.kit, "themes", "glow", "preview.png")
        self.assertEqual(os.path.normcase(os.path.normpath(installed["glow"]["preview"])),
                         os.path.normcase(os.path.normpath(expected)))
        self.assertTrue(os.path.isabs(installed["glow"]["preview"]))
        self.assertEqual(installed["glow"]["schemes"], ["Dark"])
        self.assertEqual(installed["glow"]["defaultScheme"], "Dark")
        self.assertEqual(installed["night"]["tags"], [])
        self.assertNotIn("preview", installed["night"])
        self.assertEqual(installed["glow"]["translations"], translations)
        self.assertEqual(listed["glow"]["translations"], translations)
        self.assertNotIn("translations", installed["night"])
        self.assertNotIn("translations", listed["night"])

    def test_market_json_keeps_a_catalog_preview_only_from_a_known_host(self):
        def listed(name, **changes):
            return {**self.night_entry, "id": name, "url": "https://cdn.example.com/" + name + ".zip", **changes}

        catalog = self.write_catalog([
            listed("same-host", preview="https://CDN.example.com/same.png", tags=["dark"]),
            listed("other-host", preview="https://images.example.net/other.png"),
            listed("no-preview"),
        ])
        items = {item["id"]: item for item in self.market_json(catalog)["catalog"]}
        self.assertEqual(items["same-host"]["preview"], "https://CDN.example.com/same.png")
        self.assertEqual(items["same-host"]["tags"], ["dark"])
        self.assertNotIn("preview", items["other-host"])
        self.assertEqual(items["other-host"]["tags"], [])
        self.assertNotIn("preview", items["no-preview"])

    def readme(self, name, catalog):
        result = self.ampify("market", "readme", name, *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def publish_readme(self, archive, text):
        with open(os.path.splitext(archive)[0] + ".md", "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)

    def test_market_readme_reads_the_readme_published_next_to_the_archive(self):
        self.publish_readme(self.demo_archive, "# Demo\n\nWhat it does, in détail.\n")
        self.assertEqual(self.readme("demo", self.catalog), "# Demo\n\nWhat it does, in détail.\n")
        self.assertEqual(self.readme("night", self.catalog), "", "no README: nothing, and no error")
        self.assertEqual(self.readme("unknown", self.catalog), "")

    def test_market_readme_reads_the_installed_copy_of_the_catalog_version(self):
        folder = self.write_element("glow", "extension", files={"README.md": "# Glow\n\nInstalled text.\n"})
        entry, archive = self.entry_for(folder)
        catalog = self.write_catalog([entry])
        self.assertEqual(self.install("glow", catalog).returncode, 0)
        self.publish_readme(archive, "# Glow\n\nPublished text.\n")
        self.assertEqual(self.readme("glow", catalog), "# Glow\n\nInstalled text.\n")

        newer = self.write_element("glow", "extension", version="1.1.0", files={"README.md": "# Glow\n\nText of 1.1.0.\n"})
        newer_entry, newer_archive = self.entry_for(newer)
        self.publish_readme(newer_archive, "# Glow\n\nText of 1.1.0.\n")
        catalog = self.write_catalog([newer_entry])
        self.assertEqual(self.readme("glow", catalog), "# Glow\n\nText of 1.1.0.\n",
                         "an update waits: the README of the catalog's version")

    def test_install_asks_before_writing_without_yes(self):
        result = self.ampify("install", "demo", *self.catalog_option(self.catalog), input_text="no\n")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Requested permissions: storage", result.stdout)
        self.assertIn("Cancelled", result.stdout)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "demo")))

    def test_extension_lifecycle_through_apply(self):
        install = self.install("demo")
        self.assertEqual(install.returncode, 0, install.stderr)
        self.assertIn("It is off", install.stdout)
        self.assertIn("ampify extension enable demo", install.stdout)

        self.assertIn("demo", self.ampify("list").stdout)
        enable = self.ampify("extension", "enable", "demo")
        self.assertEqual(enable.returncode, 0, enable.stderr)
        self.assertIn("Requested permissions: storage", enable.stdout)
        self.assertIn("extensions.demo.enabled = 1", self.settings_text())

        apply = self.ampify("apply")
        self.assertIn("extension demo 1.0.0", self.read("active.txt"))
        self.assertTrue(os.path.exists(os.path.join(self.kit, "reload.txt")))
        self.assertIn("loads     extension demo", apply.stdout)

        self.assertEqual(self.ampify("extension", "disable", "demo").returncode, 0)
        self.ampify("apply")
        self.assertNotIn("extension demo", self.read("active.txt"))

    def test_enable_turns_on_the_services_the_element_asks_for(self):
        folder = self.write_element("presence", "extension", permissions=["ipc.discord"])
        entry, _ = self.entry_for(folder)
        self.assertEqual(self.install("presence", self.write_catalog([entry])).returncode, 0)
        self.assertNotIn("discord.enabled", self.settings_text())

        enable = self.ampify("extension", "enable", "presence")
        self.assertEqual(enable.returncode, 0, enable.stderr)
        self.assertIn("discord.enabled = 1", self.settings_text())
        self.assertNotIn("tray.enabled", self.settings_text())

    def reload_lines(self):
        path = os.path.join(self.kit, "reload.txt")
        if not os.path.exists(path):
            return []
        return self.read("reload.txt").splitlines()

    def test_enable_and_disable_ask_a_running_kernel_to_start_and_stop(self):
        plus = self.ampify("config", "extensions", "+demo")
        self.assertEqual(plus.returncode, 1, "demo is not installed yet, so it must not be enabled")
        self.assertIn("missing or invalid", plus.stderr)

        self.assertEqual(self.install("demo").returncode, 0)
        self.assertEqual(self.reload_lines()[-1], "rescan")  # the kernel loads the new folder, still disabled

        enable = self.ampify("extension", "enable", "demo")
        self.assertEqual(enable.returncode, 0, enable.stderr)
        self.assertIn("right away", enable.stdout)
        self.assertEqual(self.reload_lines()[-1], "start demo")

        self.assertEqual(self.ampify("extension", "disable", "demo").returncode, 0)
        self.assertEqual(self.reload_lines()[-1], "stop demo")

        self.assertEqual(self.ampify("config", "extensions", "+demo").returncode, 0)
        self.assertEqual(self.reload_lines()[-1], "start demo")
        self.assertIn("extensions.demo.enabled = 1", self.settings_text())
        self.assertEqual(self.ampify("config", "extensions", "-demo").returncode, 0)
        self.assertIn("extensions.demo.enabled = 0", self.settings_text())
        self.assertEqual(self.reload_lines()[-1], "stop demo")

        # Requests are added, never replaced, so the kernel cannot miss one between two passes.
        lines = self.reload_lines()
        self.assertEqual(lines[-5:], ["rescan", "start demo", "stop demo", "start demo", "stop demo"])

        # ampify apply adds its counter after them.
        self.ampify("apply")
        self.assertEqual(self.reload_lines()[:5], lines[:5])
        self.assertRegex(self.reload_lines()[-1], r"^[0-9]+$")

    def test_app_requests_name_the_app(self):
        page = self.write_element("demo", "app")
        entry, _ = self.entry_for(page)
        catalog = self.write_catalog([entry])
        self.assertEqual(self.install("demo", catalog).returncode, 0)
        enable = self.ampify("app", "enable", "demo")
        self.assertEqual(enable.returncode, 0, enable.stderr)
        self.assertIn("apps.demo.enabled = 1", self.settings_text())
        self.assertEqual(self.reload_lines()[-1], "start app:demo")
        self.assertEqual(self.ampify("app", "disable", "demo").returncode, 0)
        self.assertEqual(self.reload_lines()[-1], "stop app:demo")

    def test_snippet_enable_writes_no_request(self):
        self.assertEqual(self.install("calm").returncode, 0)
        before = self.reload_lines()
        self.assertEqual(self.ampify("snippet", "enable", "calm").returncode, 0)
        self.assertIn("snippets.calm.enabled = 1", self.settings_text())
        self.assertEqual(self.reload_lines(), before)

    def test_checksum_mismatch_is_refused(self):
        wrong = dict(self.demo_entry, id="broken", sha256="0" * 64)
        catalog = self.write_catalog([wrong])
        result = self.install("broken", catalog)
        self.assertEqual(result.returncode, 1)
        self.assertIn("SHA-256 differs", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "broken")))

    def test_path_traversal_in_an_archive_is_refused(self):
        evil_archive = os.path.join(self.packages, "evil.zip")
        with zipfile.ZipFile(evil_archive, "w") as bundle:
            with open(os.path.join(self.demo_folder, "manifest.json"), encoding="utf-8") as handle:
                bundle.writestr("manifest.json", handle.read().replace('"demo"', '"evil"').replace('"Demo"', '"Evil"'))
            bundle.writestr("../escape.js", "Ampify.log('pwned');")
        manifest = read_json(os.path.join(self.demo_folder, "manifest.json"))
        entry = pack.catalog_entry(dict(manifest, id="evil"), file_url(evil_archive), sha256_of(evil_archive))
        catalog = self.write_catalog([entry])

        result = self.install("evil", catalog)
        self.assertEqual(result.returncode, 1)
        self.assertIn("archive refused", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "escape.js")))
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "evil")))

    def test_theme_selection_scheme_and_clear(self):
        self.write_settings("theme.schedule = 07:00=Light,19:00=Dark", "theme.live_reload = 0")
        self.assertEqual(self.install("night").returncode, 0)
        choose = self.ampify("theme", "set", "night", "--scheme", "Dark")
        self.assertEqual(choose.returncode, 0, choose.stderr)
        self.assertIn("theme.active = night", self.settings_text())
        self.ampify("apply")
        self.assertIn("theme night 1.0.0 scheme=Dark", self.read("active.txt"))

        # A scheme belongs to the theme it was chosen for: setting the same theme again keeps it, another theme starts
        # on its own default, and "auto" follows Windows whatever the theme.
        again = self.ampify("theme", "set", "night")
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertIn("theme.scheme = Dark", self.settings_text())
        dusk_entry, _ = self.entry_for(self.write_element("dusk", "theme"))
        self.assertEqual(self.install("dusk", self.write_catalog([self.night_entry, dusk_entry])).returncode, 0)
        other = self.ampify("theme", "set", "dusk")
        self.assertEqual(other.returncode, 0, other.stderr)
        self.assertNotIn("theme.scheme", self.settings_text())
        self.assertEqual(self.ampify("config", "theme.scheme", "auto").returncode, 0)
        self.assertEqual(self.ampify("theme", "set", "night").returncode, 0)
        self.assertIn("theme.scheme = auto", self.settings_text())

        self.ampify("theme", "set", "night", "--scheme", "Dark")
        self.assertEqual(self.ampify("theme", "clear").returncode, 0)
        self.assertNotIn("theme.scheme", self.settings_text())
        self.ampify("apply")
        self.assertNotIn("theme night", self.read("active.txt"))
        self.assertIn("theme.schedule = 07:00=Light,19:00=Dark", self.settings_text())
        self.assertIn("theme.live_reload = 0", self.settings_text())

    def test_theme_names_checks_the_stable_names_against_saved_trees(self):
        tree = os.path.join(self.tmp, "tree.json")
        with open(tree, "w", encoding="utf-8") as handle:
            handle.write('{"version":1,"nodes":[{"index":0,"type":"Grid","name":"Nothing","parent":-1,"depth":0}]}')
        result = self.ampify("theme", "names", tree)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("Stable names checked against 1 tree(s):", result.stdout)
        self.assertIn("Found in no tree", result.stdout)

        broken = os.path.join(self.tmp, "broken.json")
        with open(broken, "w", encoding="utf-8") as handle:
            handle.write("[]")
        self.assertEqual(self.ampify("theme", "names", broken).returncode, 2)
        self.assertEqual(self.ampify("theme", "names").returncode, 2)

    def test_unknown_id_is_not_in_the_catalog(self):
        result = self.install("fantome")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not in the catalog", result.stderr)

    def test_remote_catalog_must_be_https(self):
        result = self.ampify("market", "--catalog", "http://127.0.0.1:9/catalog.json")
        self.assertEqual(result.returncode, 1)

    def test_remove_keeps_a_backup_that_restores_the_element(self):
        self.assertEqual(self.install("demo").returncode, 0)
        self.ampify("extension", "enable", "demo")
        removed = self.ampify("remove", "demo")
        self.assertEqual(removed.returncode, 0, removed.stderr)
        snapshot = re.search(r"Backup made first: (\S+)", removed.stdout).group(1)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "demo")))
        self.assertNotIn("extensions.demo.enabled", self.settings_text())
        self.assertEqual(self.reload_lines()[-2:], ["stop demo", "rescan"])

        self.assertIn(snapshot, self.ampify("backup", "list").stdout)
        restored = self.ampify("restore", "--backup", snapshot)
        self.assertEqual(restored.returncode, 0, restored.stderr)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "demo", "manifest.json")))
        self.assertIn("extensions.demo.enabled = 1", self.settings_text())

    def test_update_element_takes_the_newer_catalog_version_and_restarts_it(self):
        self.assertEqual(self.install("demo").returncode, 0)
        self.assertEqual(self.ampify("extension", "enable", "demo").returncode, 0)
        same = self.ampify("update", "demo", *self.catalog_option(self.catalog))
        self.assertIn("already up to date", same.stdout)

        newer_folder = self.write_element("demo", "extension", version="1.1.0", permissions=["storage"])
        newer_entry, _ = self.entry_for(newer_folder)
        catalog = self.write_catalog([newer_entry, self.night_entry, self.calm_entry])
        result = self.ampify("update", "demo", "--yes", *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("updated", result.stdout)
        self.assertIn("It stays on", result.stdout)
        self.assertNotIn("It is off", result.stdout)
        self.assertIn('"version": "1.1.0"', self.read("extensions", "demo", "manifest.json"))
        self.assertEqual(self.reload_lines()[-1], "restart demo")

    def test_update_elements_brings_every_element_up_and_writes_active_txt(self):
        self.assertEqual(self.install("demo").returncode, 0)
        self.assertEqual(self.ampify("extension", "enable", "demo").returncode, 0)
        newer_folder = self.write_element("demo", "extension", version="1.1.0")
        newer_entry, _ = self.entry_for(newer_folder)
        catalog = self.write_catalog([newer_entry, self.night_entry, self.calm_entry])

        result = self.ampify("update", "--elements", *self.catalog_option(catalog))

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("1 element(s) updated", result.stdout)
        self.assertIn('"version": "1.1.0"', self.read("extensions", "demo", "manifest.json"))
        self.assertIn("extension demo 1.1.0", self.read("active.txt"))

    def test_update_elements_offline_does_not_count_the_kept_catalog_as_a_look(self):
        self.assertEqual(self.install("demo").returncode, 0)
        os.makedirs(os.path.join(self.kit, "cache"), exist_ok=True)
        with open(self.write_catalog([self.demo_entry]), encoding="utf-8") as handle:
            published = handle.read().replace("file:///", "https://example.com/")
        with open(os.path.join(self.kit, "cache", "catalog.json"), "w", encoding="utf-8") as handle:
            handle.write(published)

        result = self.ampify("update", "--elements", "--catalog", "https://127.0.0.1:1/catalog.json")

        # The kernel and the daily update take 0 for "looked": they would not try again once the network is back.
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("no element updated", result.stderr)

    def counted_catalog(self, folder, counted, **changes):
        """A catalog where the element has a `counted` address, its `url` kept unless `changes` names another."""
        entry, archive = self.entry_for(folder)
        counted = archive if counted == "same" else counted
        return self.write_catalog([{**entry, "counted": file_url(counted), **changes}], name="counted.json")

    def test_install_takes_the_counted_address_first(self):
        gone = file_url(os.path.join(self.tmp, "gone.zip"))
        result = self.install("demo", self.counted_catalog(self.demo_folder, "same", url=gone))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "demo", "manifest.json")))

    def test_install_falls_back_to_the_url_when_the_counted_address_fails_or_gives_another_file(self):
        for counted in (os.path.join(self.tmp, "gone.zip"), self.demo_archive):
            with self.subTest(counted=counted):
                result = self.install("calm", self.counted_catalog(self.calm_folder, counted))
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("Trying the other address", result.stdout)

    def test_a_wrong_file_at_both_addresses_is_refused(self):
        catalog = self.counted_catalog(self.demo_folder, self.demo_archive, url=file_url(self.demo_archive), sha256="0" * 64)
        result = self.install("demo", catalog)
        self.assertEqual(result.returncode, 1)
        self.assertIn("SHA-256 differs", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "demo")))

    def test_no_update_takes_the_counted_address(self):
        for number, update in enumerate((("update", "demo", "--yes"), ("update", "--elements"), "auto")):
            with self.subTest(update=update):
                shutil.rmtree(self.kit, True)
                self.write_settings("kit_update = off")
                self.assertEqual(self.install("demo").returncode, 0)
                newer = self.write_element("demo", "extension", version=f"1.{number + 1}.0", permissions=["storage"])
                gone = file_url(os.path.join(self.tmp, "gone.zip"))
                catalog = self.counted_catalog(newer, "same", url=gone)
                run = (lambda: self.auto_update(catalog)) if update == "auto" else (
                    lambda: self.ampify(*update, *self.catalog_option(catalog)))
                result = run()
                self.assertIn("cannot copy: ", result.stderr)
                self.assertIn('"version": "1.0.0"', self.read("extensions", "demo", "manifest.json"))

    def test_an_element_ampify_installs_by_itself_is_not_counted(self):
        folder = self.write_element("hover-time", "extension")
        result = self.install("hover-time", self.counted_catalog(folder, "same", url=file_url(os.path.join(self.tmp, "gone.zip"))))
        self.assertEqual(result.returncode, 1, result.stdout)

    def test_market_json_lists_what_was_updated_by_itself_not_by_hand(self):
        self.assertEqual(self.install("demo").returncode, 0)
        self.assertEqual(self.install("calm").returncode, 0)
        demo, _ = self.entry_for(self.write_element("demo", "extension", version="1.1.0", permissions=["storage"]))
        calm, _ = self.entry_for(self.write_element("calm", "snippet", version="1.1.0"))
        by_hand = self.write_catalog([self.demo_entry, self.night_entry, calm])
        self.assertEqual(self.ampify("update", "calm", "--yes", *self.catalog_option(by_hand)).returncode, 0)
        self.assertEqual(self.market_json(by_hand)["ownUpdates"], [])
        os.makedirs(os.path.join(self.kit, "cache"), exist_ok=True)
        with open(os.path.join(self.kit, "cache", "own-updates.txt"), "wb") as handle:
            handle.write(b"\xff\x00 half a li")

        both = self.write_catalog([demo, self.night_entry, calm])
        self.assertEqual(self.ampify("update", "--elements", *self.catalog_option(both)).returncode, 0)

        [update] = self.market_json(both)["ownUpdates"]
        self.assertEqual((update["id"], update["version"]), ("demo", "1.1.0"))
        self.assertLess(abs(update["at"] / 1000 - time.time()), TIMEOUT_SECONDS)

    def write_stats(self, text):
        with open(os.path.join(self.tmp, "stats.json"), "w", encoding="utf-8") as handle:
            handle.write(text)

    def test_market_json_gives_the_statistics_published_beside_the_catalog(self):
        self.write_stats(json.dumps({"statsFormat": 1, "elements": {
            "demo": {"downloads": 1234, "added": "2026-10-31", "updated": "2026-12-28"},
            "night": {"downloads": -1, "added": "yesterday"}}}))
        items = {item["id"]: item for item in self.market_json(self.catalog)["catalog"]}
        self.assertEqual([items["demo"][key] for key in ("downloads", "added", "updated")], [1234, "2026-10-31", "2026-12-28"])
        for name in ("night", "calm"):
            self.assertFalse({"downloads", "added", "updated"} & set(items[name]), items[name])

    def test_missing_or_damaged_statistics_are_not_mentioned(self):
        for text in (None, "", "{", "[]", '{"statsFormat": 2, "elements": {"demo": {"downloads": 3}}}'):
            with self.subTest(text=text):
                if text is not None:
                    self.write_stats(text)
                result = self.ampify("market", "--json", *self.catalog_option(self.catalog))
                self.assertEqual((result.returncode, result.stderr), (0, ""))
                self.assertFalse(any("downloads" in item for item in json.loads(result.stdout)["catalog"]))

    def auto_update(self, catalog):
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir, exist_ok=True)
        return self.ampify("update", "--auto", "--install-dir", install_dir, *self.catalog_option(catalog))

    def test_auto_update_brings_installed_elements_to_the_catalog_version_even_with_kit_update_off(self):
        self.write_settings("kit_update = off")
        self.assertEqual(self.install("demo").returncode, 0)
        newer_folder = self.write_element("demo", "extension", version="1.1.0", permissions=["storage"])
        newer_entry, _ = self.entry_for(newer_folder)
        catalog = self.write_catalog([newer_entry, self.night_entry, self.calm_entry])

        result = self.auto_update(catalog)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"version": "1.1.0"', self.read("extensions", "demo", "manifest.json"))
        self.assertTrue(os.path.exists(os.path.join(self.kit, "cache", "elements-update.txt")))

    def test_auto_update_leaves_an_element_that_asks_for_a_new_permission_and_looks_once_a_day(self):
        self.write_settings("kit_update = off")
        self.assertEqual(self.install("demo").returncode, 0)
        newer_folder = self.write_element("demo", "extension", version="1.1.0", permissions=["storage", "notifications"])
        newer_entry, _ = self.entry_for(newer_folder)
        catalog = self.write_catalog([newer_entry, self.night_entry, self.calm_entry])

        result = self.auto_update(catalog)

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"version": "1.0.0"', self.read("extensions", "demo", "manifest.json"))
        self.assertIn("Marketplace", result.stdout)

        # This one asks for nothing new, but the day's look is done.
        newer_folder = self.write_element("demo", "extension", version="1.1.0", permissions=["storage"])
        newer_entry, _ = self.entry_for(newer_folder)
        result = self.auto_update(self.write_catalog([newer_entry, self.night_entry, self.calm_entry]))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"version": "1.0.0"', self.read("extensions", "demo", "manifest.json"))

    def test_broken_element_is_reported_and_not_loaded(self):
        self.assertEqual(self.install("demo").returncode, 0)
        self.ampify("extension", "enable", "demo")
        os.remove(os.path.join(self.kit, "extensions", "demo", "main.js"))
        self.assertIn("invalid", self.ampify("list").stdout)
        apply = self.ampify("apply")
        self.assertEqual(apply.returncode, 1)
        self.assertIn("extension demo", apply.stderr)
        self.assertNotIn("extension demo", self.read("active.txt"))


class ProfileFolderNames(AmpifyTestCase):
    """The kit lies under the user's profile, whose name may hold letters outside the system's ANSI code page (é under a
    Korean Windows, Hangul under a Western one) or inside it. Both kinds, with the temporary folder there too, as on a
    real PC: Hangul is inside the code page here and outside it on CI, é the other way round."""

    def run_in(self, base, *args, start=None):
        temp = os.path.join(base, "temp")
        os.makedirs(temp, exist_ok=True)
        return (start or self.ampify)(*args, kit=os.path.join(base, "Ampify"),
                                      environment={"TEMP": temp, "TMP": temp, "TMPDIR": temp})

    def test_install_and_list_under_a_folder_with_letters_beyond_ascii(self):
        for name in ("한글", "José"):
            with self.subTest(name=name):
                base = os.path.join(self.tmp, "Users", name)
                folder = self.write_element("demo", "extension")
                entry, archive = self.entry_for(folder)
                moved = os.path.join(base, "packages", os.path.basename(archive))
                os.makedirs(os.path.dirname(moved), exist_ok=True)
                shutil.move(archive, moved)
                entry["url"] = file_url(moved)
                catalog = os.path.join(base, "catalog.json")
                with open(catalog, "w", encoding="utf-8") as handle:
                    json.dump({"catalogVersion": 1, "extensions": [entry]}, handle, ensure_ascii=False)

                result = self.run_in(base, "install", "demo", "--yes", "--catalog", catalog)
                self.assertEqual(result.returncode, 0, result.stderr)
                main = os.path.join(base, "Ampify", "extensions", "demo", "main.js")
                self.assertTrue(os.path.isfile(main), result.stdout + result.stderr)

                listed = self.run_in(base, "market", "--json", "--catalog", catalog)
                self.assertEqual(listed.returncode, 0, listed.stderr)
                installed = {item["id"]: item for item in json.loads(listed.stdout)["installed"]}
                self.assertIn("demo", installed)
                self.assertEqual(self.run_in(base, "config", "extensions", "-demo").returncode, 0)
                with open(os.path.join(base, "Ampify", "settings.txt"), encoding="utf-8") as handle:
                    self.assertIn("extensions.demo.enabled = 0", handle.read())

    def test_a_folder_of_the_kit_named_beyond_ascii_is_listed_as_invalid(self):
        for name in ("한글", "José"):
            with self.subTest(name=name):
                base = os.path.join(self.tmp, "Lists", name)
                for kind in ("extensions", "themes"):
                    folder = os.path.join(base, "Ampify", kind, name)
                    os.makedirs(folder)
                    manifest = {"id": "other", "name": "Other", "version": "1.0.0", "kind": kind[:-1], "kitApi": "1.0"}
                    with open(os.path.join(folder, "manifest.json"), "w", encoding="utf-8") as handle:
                        json.dump(manifest, handle)
                catalog = os.path.join(base, "catalog.json")
                with open(catalog, "w", encoding="utf-8") as handle:
                    json.dump({"catalogVersion": 1, "extensions": []}, handle)

                listed = self.run_in(base, "market", "--json", "--catalog", catalog)
                self.assertEqual(listed.returncode, 0, listed.stderr)
                # The manifest was read from the folder itself: under a mangled name there is none to read.
                reason = f"must be the folder name ({name})"
                found = [item for item in json.loads(listed.stdout)["installed"]
                         if any(reason in error for error in item.get("errors", []))]
                self.assertEqual(len(found), 2, listed.stdout)
                for command in (["list"], ["theme", "list"]):
                    result = self.run_in(base, *command)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertIn(name, result.stdout)

    def write_spicetify_zip(self, archive):
        os.makedirs(os.path.dirname(archive), exist_ok=True)
        with zipfile.ZipFile(archive, "w") as packed:
            packed.writestr("Nord Theme/color.ini", "[Nord]\nmain = 2E3440\ntext = ECEFF4\n")
            packed.writestr("Nord Theme/user.css", ".main-view { color: red; }\n")

    def test_theme_import_takes_a_zip_named_beyond_ascii_from_outside_the_kit(self):
        for name in ("한글", "José"):
            with self.subTest(name=name):
                base = os.path.join(self.tmp, "Imports", name)
                archive = os.path.join(self.tmp, "Downloads", name, "café 테마.zip")
                self.write_spicetify_zip(archive)
                result = self.run_in(base, "theme", "import", archive, start=self.program)  # Windows gives it its arguments
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertTrue(os.path.isfile(os.path.join(base, "Ampify", "themes", "nord-theme", "color.ini")))

    @unittest.skipUnless(sys.platform == "win32", "a junction is a Windows folder link")
    def test_theme_import_takes_a_zip_through_a_junction(self):
        real = os.path.join(self.tmp, "real", "a", "b", "c")
        os.makedirs(real)
        link = os.path.join(self.tmp, "linked")
        made = subprocess.run(["cmd", "/c", "mklink", "/J", link, real], capture_output=True, text=True)
        self.assertEqual(made.returncode, 0, made.stdout + made.stderr)
        self.write_spicetify_zip(os.path.join(real, "theme.zip"))
        base = os.path.join(self.tmp, "Junction")
        result = self.run_in(base, "theme", "import", os.path.join(link, "theme.zip"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue(os.path.isfile(os.path.join(base, "Ampify", "themes", "nord-theme", "color.ini")))


class Activation(AmpifyTestCase):
    def test_restore_dry_run_changes_nothing(self):
        result = self.ampify("restore", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        expected = "Would stop the background launcher" if os.name == "nt" else "nothing to turn off"
        self.assertIn(expected, result.stdout)

    def test_uninstall_without_an_installed_copy_says_so(self):
        result = self.ampify("uninstall", "--dry-run", "--install-dir", os.path.join(self.tmp, "nothing-here"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("not installed", result.stderr)

    def test_uninstall_dry_run_names_the_uninstaller_and_keeps_the_data_unless_asked(self):
        folder = os.path.join(self.tmp, "install")
        os.makedirs(folder)
        open(os.path.join(folder, "ampify_setup.exe"), "wb").close()

        window = self.ampify("uninstall", "--dry-run", "--install-dir", folder)
        self.assertEqual(window.returncode, 0, window.stderr)
        self.assertIn('ampify_setup.exe" /uninstall', window.stdout)
        self.assertNotIn("/silent", window.stdout)
        self.assertNotIn("/purgedata", window.stdout)

        quiet = self.ampify("uninstall", "--dry-run", "--yes", "--install-dir", folder)
        self.assertIn("/uninstall /silent /keepdata", quiet.stdout)
        purge = self.ampify("uninstall", "--dry-run", "--yes", "--delete-data", "--install-dir", folder)
        self.assertIn("/uninstall /silent /purgedata", purge.stdout)
        self.assertTrue(os.path.exists(os.path.join(folder, "ampify_setup.exe")))

    def test_apply_from_a_build_folder_leaves_the_automatic_start_alone(self):
        result = self.ampify("apply")
        self.assertEqual(result.returncode, 0, result.stderr)
        if os.name == "nt":
            self.assertIn("not the installed one", result.stdout)
        self.assertFalse(any(line.startswith("restart ") for line in self.read("reload.txt").splitlines()))

    def test_backup_create_list_and_restore_dry_run(self):
        self.write_settings("theme.active = night")
        created = self.ampify("backup")
        self.assertEqual(created.returncode, 0, created.stderr)
        name = re.search(r"Backup created: (\S+)", created.stdout).group(1)
        self.assertIn(name, self.ampify("backup", "list").stdout)
        self.assertEqual(self.ampify("restore", "--backup", "absent-19700101-000000").returncode, 1)

        self.write_settings("theme.active = midnight")
        result = self.ampify("restore", "--backup", name, "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("theme.active = midnight", self.settings_text())

    def test_watch_reacts_to_an_edit(self):
        self.write_settings("theme.active =")
        with Following("--kit-dir", self.kit, "watch") as watch:
            watch.wait_for("initial apply")
            self.ampify("config", "theme.parts.colors", "0")
            watch.wait_for("changes detected")
        self.assertIn("theme.parts.colors = 0", self.settings_text())
        self.assertTrue(os.path.exists(os.path.join(self.kit, "active.txt")))


class KitUpdate(AmpifyTestCase):
    def make_release(self, version, sums_hash=None):
        bundle_dir = os.path.join(self.tmp, "release", version)
        os.makedirs(bundle_dir, exist_ok=True)
        archive = os.path.join(bundle_dir, f"ampify-{version}-windows-x64.zip")
        with zipfile.ZipFile(archive, "w") as bundle:
            for name in (RELEASE["files"]["cli"], RELEASE["files"]["launcher"], RELEASE["files"]["kernel"]):
                bundle.writestr(name, f"{name} {version}")
            for element in RELEASE["elements"]:  # they ship with the kit
                if not element["builtIn"]:
                    bundle.writestr(f"examples/{element['folder']}/{element['id']}/manifest.json", "{}")
        digest = sha256_of(archive)
        sums = os.path.join(bundle_dir, "SHA256SUMS.txt")
        with open(sums, "w", encoding="utf-8") as handle:
            handle.write(f"{sums_hash or digest}  ampify-{version}-windows-x64.zip\n")
        return sums

    def test_check_reports_a_newer_release(self):
        release = self.make_release("9.9.9", sums_hash="f" * 64)  # --check only reads the version
        result = self.ampify("update", "--check", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Version 9.9.9 is available", result.stdout)

    def test_two_downloads_of_one_release_at_once_do_not_break_each_other(self):
        release = self.make_release("9.9.9")
        command = [Ampify, "--kit-dir", self.kit, "update", "--release-url", file_url(release)]
        running = [subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
                   for _ in range(6)]
        ended = [(process.communicate(timeout=TIMEOUT_SECONDS)[0], process.returncode) for process in running]
        self.assertIn(0, [code for _, code in ended])
        for output, code in ended:
            self.assertTrue(code == 0 or "another ampify is updating Ampify" in output, output)

    def test_same_or_older_release_is_up_to_date(self):
        release = self.make_release("0.1.0")
        result = self.ampify("update", "--release-url", file_url(release))
        self.assertIn("up to date", result.stdout)

    @needs_apple_music_closed
    def test_apply_replaces_the_files_and_keeps_the_old_ones(self):
        release = self.make_release("9.9.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        with open(os.path.join(install_dir, "ampify.exe"), "w", encoding="utf-8") as handle:
            handle.write("old")

        result = self.ampify("update", "--apply", "--release-url", file_url(release),
                          "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        with open(os.path.join(install_dir, "ampify.exe"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "ampify.exe 9.9.9")
        with open(os.path.join(install_dir, "ampify.exe.old"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "old")
        self.assertTrue(os.path.exists(os.path.join(install_dir, "ampify_kernel.dll")))
        # The update puts the Marketplace and the playback guard in the user's folder too, and leaves the catalog
        # elements to the Marketplace. That an older copy is replaced is tested in tests/kit/kit_tests.cpp.
        self.assertTrue(os.path.exists(os.path.join(self.kit, "apps", "marketplace", "manifest.json")))
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "playback-guard", "manifest.json")))
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "now-playing")))

    def test_auto_update_looks_once_a_day(self):
        release = self.make_release("0.1.0")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        result = self.ampify("update", "--auto", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("up to date", result.stdout)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "cache", "auto-update.txt")))

        os.remove(release)  # a second look would fail: the day's answer must be kept
        result = self.ampify("update", "--auto", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)

    @needs_apple_music_closed
    def test_auto_update_installs_a_newer_release_on_its_own(self):
        release = self.make_release("9.9.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        result = self.ampify("update", "--auto", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        with open(os.path.join(install_dir, "ampify.exe"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "ampify.exe 9.9.9")

    def write_offer(self, version, accepted):
        os.makedirs(os.path.join(self.kit, "cache"), exist_ok=True)
        with open(os.path.join(self.kit, "cache", "update-offer.txt"), "w", encoding="utf-8") as handle:
            handle.write(f"version={version}\nat={int(time.time())}\naccepted={1 if accepted else 0}\n")

    def test_ask_leaves_a_release_alone_for_a_week_once_its_notification_was_ignored(self):
        release = self.make_release("9.9.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        self.write_settings("kit_update = ask")
        self.write_offer("9.9.9", accepted=False)
        result = self.ampify("update", "--auto", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("not offered again yet", result.stdout)
        self.assertFalse(os.path.exists(os.path.join(install_dir, "ampify.exe")))

    @needs_apple_music_closed
    def test_ask_installs_a_release_whose_notification_was_clicked_earlier(self):
        release = self.make_release("9.9.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        self.write_settings("kit_update = ask")
        self.write_offer("9.9.9", accepted=True)  # clicked while Apple Music was open: the next run installs it
        result = self.ampify("update", "--auto", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        with open(os.path.join(install_dir, "ampify.exe"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "ampify.exe 9.9.9")

    @unittest.skipUnless(os.name == "nt", "a file held open blocks its deletion on Windows only")
    @needs_apple_music_closed
    def test_apply_keeps_going_when_an_older_old_file_still_runs(self):
        release = self.make_release("9.9.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        for name in ("ampify.exe", "ampify.exe.old"):
            with open(os.path.join(install_dir, name), "w", encoding="utf-8") as handle:
                handle.write(name)
        # A launcher started before the last update still runs from ampify.exe.old: the file cannot be removed.
        with open(os.path.join(install_dir, "ampify.exe.old"), encoding="utf-8"):
            result = self.ampify("update", "--apply", "--release-url", file_url(release), "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        with open(os.path.join(install_dir, "ampify.exe.1.old"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "ampify.exe")

    @needs_apple_music_closed
    def test_wrong_checksum_refuses_the_update(self):
        release = self.make_release("9.9.9", sums_hash="f" * 64)
        result = self.ampify("update", "--apply", "--release-url", file_url(release),
                          "--install-dir", os.path.join(self.tmp, "install"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("wrong SHA-256", result.stderr)


def api_members():
    """Member names of the API pages (the last segment of each `Ampify.a.b` path), checked against ampify.d.ts."""
    text = ""
    for name in ("api", "api-player", "api-interface", "api-audio", "api-automix", "api-services"):
        with open(os.path.join(ROOT, "docs", "extensions", name + ".md"), encoding="utf-8") as handle:
            text += handle.read()
    paths = re.findall(r"Ampify\.([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)", text)
    # `then` is Promise's method (Ampify.ready.then), not a member of the Ampify object.
    names = {path.split(".")[-1] for path in paths} - {"then"}
    return sorted(names)


class Build(AmpifyTestCase):
    def test_build_and_pack_write_the_same_archive_and_the_same_entry(self):
        folder = self.write_element("demo-same-as-pack", "extension", permissions=["storage"],
                                    files={".hidden": "left out"})
        os.makedirs(os.path.join(folder, "lib"))
        with open(os.path.join(folder, "lib", "helper.js"), "w", encoding="utf-8") as handle:
            handle.write("export {};\n")
        manifest_path = os.path.join(folder, "manifest.json")
        manifest = read_json(manifest_path)
        manifest.update(tags=["demo"], translations={"fr": {"name": "Démo", "description": "Un test."}})
        with open(manifest_path, "w", encoding="utf-8") as handle:
            json.dump(manifest, handle)
        built = os.path.join(self.tmp, "built.zip")
        packed = os.path.join(self.tmp, "packed.zip")
        result = self.ampify("build", folder, built)
        self.assertEqual(result.returncode, 0, result.stderr)
        digest = pack.pack(folder, packed)["sha256"]
        self.assertEqual(sha256_of(built), digest)

        printed = json.loads(result.stdout[result.stdout.index("{\n"):])
        expected = pack.catalog_entry(manifest, "https://...", digest, translated=True)
        self.assertEqual(printed, expected)

    def test_the_archive_of_an_earlier_version_kept_in_the_folder_stays_out_of_the_next_one(self):
        folder = self.write_element("demo-in-place", "extension")
        clean = pack.pack(folder, os.path.join(self.tmp, "clean.zip"))["sha256"]
        with open(os.path.join(folder, "demo-in-place-0.9.0.zip"), "w", encoding="utf-8") as handle:
            handle.write("built here before")
        result = self.ampify("build", ".", cwd=folder)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(sha256_of(os.path.join(folder, "demo-in-place-1.0.0.zip")), clean)
        self.assertEqual(pack.pack(folder, os.path.join(self.tmp, "again.zip"))["sha256"], clean)

    def test_build_refuses_a_starter_left_as_it_is(self):
        self.assertEqual(self.ampify("new", "theme", "fresh-theme").returncode, 0)
        result = self.ampify("build", os.path.join(self.tmp, "fresh-theme"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("your-github-username", result.stderr)
        self.assertIn("Describe it here.", result.stderr)

    def test_build_refuses_an_invalid_element_and_writes_nothing(self):
        folder = self.write_element("demo-bad", "extension")
        os.remove(os.path.join(folder, "main.js"))
        out = os.path.join(self.tmp, "bad.zip")
        result = self.ampify("build", folder, out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("invalid", result.stderr)
        self.assertFalse(os.path.exists(out))

    def test_build_refuses_to_overwrite(self):
        folder = self.write_element("demo-over", "extension")
        out = os.path.join(self.tmp, "over.zip")
        with open(out, "w", encoding="utf-8") as handle:
            handle.write("busy")
        result = self.ampify("build", folder, out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("already exists", result.stderr)


class Publish(AmpifyTestCase):
    """The parts of `ampify publish` that need no network: the checks, --dry-run and the path without gh."""

    def ampify_without_gh(self, *args):
        empty = os.path.join(self.tmp, "empty-path")
        os.makedirs(empty, exist_ok=True)
        # Some terminals set this variable, which already keeps Windows out of the current folder: users have it unset.
        env = {name: value for name, value in os.environ.items() if name.upper() != "NODEFAULTCURRENTDIRECTORYINEXEPATH"}
        return subprocess.run(
            [Ampify, "--kit-dir", self.kit, *args], capture_output=True, text=True, encoding="utf-8",
            cwd=self.tmp, timeout=TIMEOUT_SECONDS, env={**env, "PATH": empty},
        )

    def test_publish_needs_a_folder(self):
        result = self.ampify("publish")
        self.assertEqual(result.returncode, 2)
        self.assertIn("publish needs the element folder", result.stderr)

    def test_publish_refuses_a_starter_left_as_it_is(self):
        self.assertEqual(self.ampify("new", "snippet", "fresh-snippet").returncode, 0)
        result = self.ampify("publish", os.path.join(self.tmp, "fresh-snippet"), "--dry-run")
        self.assertEqual(result.returncode, 1)
        self.assertIn("nothing was sent", result.stderr)
        self.assertIn("your-github-username", result.stderr)

    def test_publish_refuses_an_invalid_element(self):
        folder = self.write_element("demo-pub-bad", "extension")
        os.remove(os.path.join(folder, "main.js"))
        result = self.ampify("publish", folder, "--dry-run")
        self.assertEqual(result.returncode, 1)
        self.assertIn("invalid, nothing was sent", result.stderr)
        self.assertIn("run ampify publish again", result.stderr)

    def test_publish_refuses_an_element_whose_test_fails(self):
        folder = self.write_element("demo-pub-broken", "extension", files={"main.js": "this is not (javascript\n"})
        result = self.ampify("publish", folder, "--dry-run")
        self.assertEqual(result.returncode, 1)
        self.assertIn("The test failed, nothing was sent", result.stderr)

    def test_dry_run_without_gh_prints_the_numbered_steps(self):
        folder = self.write_element("demo-pub-steps", "extension", version="0.3.0", permissions=["notifications"])
        result = self.ampify_without_gh("publish", folder, "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("nothing was sent", result.stdout)
        self.assertIn("(gh) is not installed", result.stdout)
        self.assertIn("1. Sign in to GitHub and open https://github.com/Shirowwww/ampify-catalog", result.stdout)
        self.assertIn("sources/demo-pub-steps/", result.stdout)
        self.assertIn("add-demo-pub-steps-0.3.0", result.stdout)
        self.assertIn("not opened", result.stdout)

    @unittest.skipUnless(os.name == "nt", "Windows alone looks for programs in the current folder")
    def test_a_gh_lying_in_the_current_folder_is_not_run(self):
        folder = self.write_element("demo-pub-planted", "extension")
        shutil.copy(os.path.join(os.environ["SystemRoot"], "System32", "curl.exe"), os.path.join(self.tmp, "gh.exe"))
        result = self.ampify_without_gh("publish", folder, "--dry-run")
        self.assertIn("(gh) is not installed", result.stdout)

    @unittest.skipUnless(shutil.which("gh"), "the GitHub CLI (gh) is not installed here")
    def test_dry_run_with_gh_prints_the_plan_and_sends_nothing(self):
        folder = self.write_element("demo-pub-plan", "theme", version="2.0.1")
        result = self.ampify("publish", folder, "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--dry-run: nothing was sent.", result.stdout)
        self.assertIn("2.0.1 (theme, demo-pub-plan)", result.stdout)
        self.assertIn("create the branch add-demo-pub-plan-2.0.1", result.stdout)
        self.assertIn("open a pull request on Shirowwww/ampify-catalog", result.stdout)


class Inspection(AmpifyTestCase):
    def test_inspect_lists_files_with_checksums(self):
        folder = self.write_element("demo-look", "extension")
        result = self.ampify("inspect", folder)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertRegex(result.stdout, r"[0-9a-f]{64}  main\.js")

    def test_inspect_rejects_an_unknown_kind(self):
        result = self.ampify("inspect", "widget", "demo")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown type", result.stderr)

    def test_types_declares_every_member_of_section_5(self):
        path = os.path.join(self.tmp, "ampify.d.ts")
        result = self.ampify("types", path)
        self.assertEqual(result.returncode, 0, result.stderr)
        with open(path, encoding="utf-8") as handle:
            declared = handle.read()
        # A declaration: the name followed by a parameter list, a type or an object (`get(`, `version:`, `config: {`).
        missing = [name for name in api_members()
                   if not re.search(r"\b%s\s*[(<:?]" % re.escape(name), declared)]
        self.assertEqual(missing, [])

    def test_types_names_every_kind_of_node(self):
        with open(os.path.join(ROOT, "src", "core", "ui", "ui_vocab.hpp"), encoding="utf-8") as handle:
            table = handle.read().split("kPrimitives[] = {")[1].split("\n};")[0]
        path = os.path.join(self.tmp, "ampify.d.ts")
        self.assertEqual(self.ampify("types", path).returncode, 0)
        with open(path, encoding="utf-8") as handle:
            kinds = re.search(r'^  type: ("stack".*);$', handle.read(), re.MULTILINE).group(1)
        self.assertEqual(set(re.findall(r'"(\w+)"', kinds)), set(re.findall(r'\.name = "(\w+)"', table)))

    def test_types_refuses_to_overwrite_without_yes(self):
        path = os.path.join(self.tmp, "ampify.d.ts")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write("my file")
        result = self.ampify("types", path)
        self.assertEqual(result.returncode, 1)
        self.assertIn("already exists", result.stderr)
        with open(path, encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "my file")
        self.assertEqual(self.ampify("types", path, "--yes").returncode, 0)


class Diagnostics(AmpifyTestCase):
    def test_empty_kit_is_a_warning_not_an_error(self):
        result = self.ampify("doctor")
        self.assertIn("Ampify folder missing", result.stdout)
        self.assertIn("Summary", result.stdout)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("Summary: 0 error(s)", result.stdout)

    def test_enabled_element_that_is_missing_is_reported(self):
        self.write_settings("extensions.ghost.enabled = 1")
        result = self.ampify("doctor")
        self.assertIn("enabled but not loaded", result.stdout)
        self.assertIn("ghost", result.stdout)


class Report(AmpifyTestCase):
    def write_kit(self):
        logs = os.path.join(self.kit, "logs")
        os.makedirs(logs)
        user = os.environ.get("USERNAME") or os.environ.get("USER") or "nobody"
        home = os.path.expanduser("~")
        with open(os.path.join(logs, "AppleMusic.log"), "w", encoding="utf-8") as handle:
            handle.write(
                f"[08:00:00.000] Kernel loaded from {home}\\Ampify for {user}\n"
                '[08:00:01.000] Player: cover of "Secret Song Title": address '
                '"amp-artwork-id://17820666364333712412.dbid/783EDFEC-D43D-47E2-B448-8ECCFFE09C81_1.1"\n'
                '[08:00:02.000] Theme "glass": 750 value(s) applied\n'
                "[08:00:03.000] UI thread stalled 640 ms, while: theme tick\n"
                + "[08:00:04.000] UI thread stack after 312 ms: ntdll.dll 1a\n" * 8
            )
        with open(os.path.join(self.kit, "settings.txt"), "w", encoding="utf-8") as handle:
            handle.write("theme.active = glass\nextensions.scrobbler.session_key = abc123secret\n")
        return user

    def test_report_gathers_the_state_with_names_and_music_taken_out(self):
        user = self.write_kit()
        out = os.path.join(self.tmp, "report.zip")
        result = self.ampify("report", out)
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(out) as bundle:
            names = bundle.namelist()
            text = "\n".join(bundle.read(name).decode("utf-8", "replace") for name in names)
        for expected in ("README.txt", "system.txt", "doctor.txt", "settings.txt", "logs/AppleMusic.log", "freezes.txt"):
            self.assertIn(expected, names)
        self.assertIn('Theme "glass": 750 value(s) applied', text)
        with zipfile.ZipFile(out) as bundle:
            freezes = bundle.read("freezes.txt").decode("utf-8")
            doctor = bundle.read("doctor.txt").decode("utf-8")
            system = bundle.read("system.txt").decode("utf-8")
            crashes = bundle.read("crashes.txt").decode("utf-8") if os.name == "nt" else ""
        if os.name == "nt":
            self.assertRegex(system, r"(?m)^Windows: Windows \d+ .*, build \d+\.\d+$")
            self.assertRegex(system, r"(?m)^Language: [a-z]{2,3}\b.*, interface [a-z]{2,3}\b")
            self.assertRegex(crashes, r"^(No crash of Apple Music|== \d{4}-\d\d-\d\d \d\d:\d\d:\d\d Application (Error|Hang)\n)")
        self.assertIn("AppleMusic.log: 1 stall(s), the longest 640 ms", freezes)
        self.assertIn("UI thread stalled 640 ms, while: theme tick", freezes)
        self.assertIn("freeze log: on", doctor)
        self.assertIn("stalled 640 ms", doctor)
        self.assertIn("UI thread stack after", freezes)
        self.assertNotIn("UI thread stack after", doctor)
        self.assertIn("theme.active = glass", text)
        self.assertIn("session_key = <hidden>", text)
        for secret in ("Secret Song", "abc123secret", "17820666364333712412", "783EDFEC"):
            self.assertNotIn(secret, text)
        if len(user) >= 3:
            self.assertNotRegex(text, r"(?i)(?<![A-Za-z0-9_])" + re.escape(user) + r"(?![A-Za-z0-9_])")

    def test_report_refuses_to_overwrite(self):
        out = os.path.join(self.tmp, "taken.zip")
        with open(out, "w", encoding="utf-8") as handle:
            handle.write("busy")
        result = self.ampify("report", out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("already exists", result.stderr)


class Development(AmpifyTestCase):
    def write_journal(self, text):
        os.makedirs(os.path.join(self.kit, "logs"), exist_ok=True)
        path = os.path.join(self.kit, "logs", "AppleMusic.log")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
        return path

    def test_logs_prints_the_last_lines(self):
        self.write_journal("un\ndeux\ntrois\nquatre\ncinq\n")
        result = self.ampify("logs", "2")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.splitlines(), ["quatre", "cinq"])

    def test_logs_without_journal_says_so(self):
        result = self.ampify("logs")
        self.assertEqual(result.returncode, 0)
        self.assertIn("No log yet", result.stdout)

    def test_logs_follow_prints_lines_added_later(self):
        path = self.write_journal("before\n")
        with Following("--kit-dir", self.kit, "logs", "--follow") as logs:
            logs.wait_for("before")
            with open(path, "a", encoding="utf-8") as handle:
                handle.write("after\n")
            logs.wait_for("after")
        self.assertEqual([line.strip() for line in logs.lines], ["before", "after"])

    def test_logs_follow_ends_with_its_reader(self):
        path = self.write_journal("before\n")
        with subprocess.Popen([Ampify, "--kit-dir", self.kit, "logs", "--follow", "--interval", "100"],
                              stdout=subprocess.PIPE) as logs:
            self.assertEqual(logs.stdout.readline().strip(), b"before")
            logs.stdout.close()
            try:
                with open(path, "a", encoding="utf-8") as handle:
                    handle.write("after\n")
                logs.wait(timeout=20)
            finally:
                logs.kill()

    def test_logs_follow_waits_for_the_end_of_a_line_half_written(self):
        path = self.write_journal("before\nhalf")
        with Following("--kit-dir", self.kit, "logs", "--follow") as logs:
            logs.wait_for("before")
            with open(path, "a", encoding="utf-8") as handle:
                handle.write(" a line\n")
            logs.wait_for("a line")
        self.assertEqual([line.strip() for line in logs.lines], ["before", "half a line"])

    def test_dev_copies_the_element_into_the_kit_enables_it_and_asks_for_its_restart(self):
        folder = self.write_element("demo-dev", "extension")
        result = self.ampify("dev", folder, "--max-cycles", "1")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "demo-dev", "main.js")))
        self.assertRegex(self.settings_text(), r"extensions\.demo-dev\.enabled\s*=\s*1")
        self.assertIn("restart demo-dev", self.read("reload.txt").splitlines())
        inspected = self.ampify("inspect", "extension", "demo-dev")
        self.assertEqual(inspected.returncode, 0, inspected.stderr)
        self.assertRegex(inspected.stdout, r"enabled\s+yes")

    def test_dev_keeps_the_working_copy_when_an_edit_breaks_it(self):
        folder = self.write_element("demo-broken", "extension")
        with Following("--kit-dir", self.kit, "dev", folder) as dev:
            dev.wait_for("reloaded")
            with open(os.path.join(folder, "manifest.json"), "w", encoding="utf-8") as handle:
                handle.write("{ broken")
            dev.wait_for("invalid, Ampify keeps the previous version")
        self.assertEqual(read_json(os.path.join(self.kit, "extensions", "demo-broken", "manifest.json"))["id"], "demo-broken")

    def test_dev_refuses_an_invalid_element(self):
        folder = self.write_element("demo-no-main", "extension")
        os.remove(os.path.join(folder, "main.js"))
        result = self.ampify("dev", folder, "--max-cycles", "1")
        self.assertEqual(result.returncode, 1)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions", "demo-no-main")))


class Verification(AmpifyTestCase):
    def test_test_runs_the_example_in_the_engine_and_writes_nothing_to_the_kit(self):
        folder = os.path.join(ROOT, "examples", "hello-extension")
        result = self.ampify("test", folder + os.sep)  # as the shells complete a folder
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("loaded and run without error", result.stdout)
        self.assertIn("Hello, launch #1", result.stdout)
        self.assertFalse(os.path.exists(self.kit))

    def test_test_refuses_a_call_without_its_permission(self):
        folder = self.write_element("demo-denied", "extension", files={"main.js": 'Ampify.storage.get("x", 0);\n'})
        result = self.ampify("test", folder)
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing permission: storage", result.stdout)

    def test_test_runs_the_react_panel_example(self):
        folder = os.path.join(ROOT, "examples", "react-panel")
        result = self.ampify("test", folder)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("loaded and run without error", result.stdout)
        self.assertIn("React panel ready", result.stdout)


class Transfer(AmpifyTestCase):
    def test_export_leaves_out_the_token_of_settings_saved_as_utf_16(self):
        os.makedirs(self.kit)
        with open(os.path.join(self.kit, "settings.txt"), "w", encoding="utf-16") as handle:  # PowerShell 5's `>`
            handle.write("remote.token = " + "a" * 40 + "\nlanguage = fr\n")
        archive = os.path.join(self.tmp, "export.zip")
        self.assertEqual(self.ampify("export", archive).returncode, 0)
        with zipfile.ZipFile(archive) as bundle:
            self.assertEqual(bundle.read("settings.txt").decode("utf-8").splitlines(), ["language = fr"])

    def export_one(self, name):
        folder = self.write_element(name, "extension")
        self.assertEqual(self.ampify("dev", folder, "--max-cycles", "1").returncode, 0)
        out = os.path.join(self.tmp, name + ".zip")
        result = self.ampify("export", out)
        self.assertEqual(result.returncode, 0, result.stderr)
        return out

    def test_profile_save_use_list_and_delete(self):
        self.write_settings("catalog.url = https://example.org/a.json")
        self.assertEqual(self.ampify("profile", "save", "work").returncode, 0)
        self.write_settings("catalog.url = https://example.org/b.json")
        result = self.ampify("profile", "use", "work")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Previous state backed up", result.stdout)
        self.assertIn("catalog.url = https://example.org/a.json", self.settings_text())
        self.assertIn("work", self.ampify("profile", "list").stdout.split())
        self.assertEqual(self.ampify("profile", "delete", "work").returncode, 0)
        self.assertIn("No profile", self.ampify("profile", "list").stdout)

    def test_tokens_and_keys_stay_out_of_profiles_and_exports(self):
        token = "t0k3n" * 8
        self.write_settings("remote.enabled = 1", "remote.token = " + token, "extensions.scrobbler.apiSecret = " + token)
        self.assertEqual(self.ampify("profile", "save", "home").returncode, 0)
        with open(os.path.join(self.kit, "profiles", "home", "settings.txt"), encoding="utf-8") as handle:
            profile = handle.read()
        self.assertIn("remote.enabled", profile)
        self.assertNotIn(token, profile)
        self.assertEqual(self.ampify("profile", "use", "home").returncode, 0)
        self.assertIn("remote.token = " + token, self.settings_text())
        self.assertIn("extensions.scrobbler.apiSecret = " + token, self.settings_text())

        out = self.export_one("demo-secret")
        with zipfile.ZipFile(out) as bundle:
            exported = bundle.read("settings.txt").decode("utf-8")
        self.assertIn("remote.enabled", exported)
        self.assertNotIn(token, exported)
        self.assertEqual(self.ampify("import", out, "--yes").returncode, 0)
        self.assertIn("remote.token = " + token, self.settings_text())
        self.assertIn("extensions.scrobbler.apiSecret = " + token, self.settings_text())

    def test_profile_name_and_missing_profile_are_refused(self):
        self.assertEqual(self.ampify("profile", "save", "Pas Bon").returncode, 1)
        result = self.ampify("profile", "use", "absent")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not found", result.stderr)

    def test_export_refuses_to_overwrite(self):
        out = os.path.join(self.tmp, "taken.zip")
        with open(out, "w", encoding="utf-8") as handle:
            handle.write("busy")
        result = self.ampify("export", out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("already exists", result.stderr)

    def test_export_then_import_restores_elements_and_settings(self):
        out = self.export_one("demo-trans")
        with zipfile.ZipFile(out) as bundle:
            names = bundle.namelist()
        self.assertIn("Ampify-EXPORT", names)
        self.assertIn("extensions/demo-trans/manifest.json", names)
        self.assertFalse(any(name.startswith(("backups", "logs", "profiles", "cache")) for name in names))

        shutil.rmtree(self.kit)
        dry = self.ampify("import", out, "--dry-run")
        self.assertEqual(dry.returncode, 0, dry.stderr)
        self.assertIn("nothing was written", dry.stdout)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "extensions")))

        result = self.ampify("import", out, "--yes")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(os.path.exists(os.path.join(self.kit, "extensions", "demo-trans", "manifest.json")))
        self.assertRegex(self.settings_text(), r"extensions\.demo-trans\.enabled\s*=\s*1")

    def test_import_puts_back_file_names_of_every_alphabet(self):
        folder = self.write_element("demo-names", "extension")
        for name in ("Обложка.txt", "日本.txt"):
            with open(os.path.join(folder, name), "w", encoding="utf-8") as handle:
                handle.write(name)
        self.assertEqual(self.ampify("dev", folder, "--max-cycles", "1").returncode, 0)
        out = os.path.join(self.tmp, "names.zip")
        self.assertEqual(self.ampify("export", out).returncode, 0)
        shutil.rmtree(self.kit)
        result = self.ampify("import", out, "--yes")
        self.assertEqual(result.returncode, 0, result.stderr)
        for name in ("Обложка.txt", "日本.txt"):
            self.assertEqual(self.read("extensions", "demo-names", name), name)

    def test_import_leaves_out_a_broken_element_and_puts_the_rest_back(self):
        self.write_saved("play-history", {"entries": ["one"]})
        for name in ("demo-whole", "demo-odd"):
            shutil.copytree(self.write_element(name, "extension"), os.path.join(self.kit, "extensions", name))
        odd = os.path.join(self.kit, "extensions", "demo-odd")
        with open(os.path.join(odd, "manifest.json"), encoding="utf-8") as handle:
            manifest = json.load(handle)
        with open(os.path.join(odd, "manifest.json"), "w", encoding="utf-8") as handle:
            json.dump({**manifest, "unknownField": 1}, handle)  # the kernel loads it all the same
        os.makedirs(os.path.join(self.kit, "extensions", "notes"))
        with open(os.path.join(self.kit, "extensions", "notes", "readme.txt"), "w", encoding="utf-8") as handle:
            handle.write("mine")
        out = os.path.join(self.tmp, "all.zip")
        self.assertEqual(self.ampify("export", out).returncode, 0)
        shutil.rmtree(self.kit)
        result = self.ampify("import", out, "--yes")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("left out: notes (manifest.json missing from the folder)", result.stdout)
        self.assertEqual(sorted(os.listdir(os.path.join(self.kit, "extensions"))), ["demo-odd", "demo-whole"])
        self.assertEqual(self.waiting("play-history"), {"entries": ["one"]})

    def write_saved(self, name, values):
        os.makedirs(os.path.join(self.kit, "storage"), exist_ok=True)
        with open(os.path.join(self.kit, "storage", name + ".json"), "w", encoding="utf-8") as handle:
            json.dump(values, handle)

    def waiting(self, name):
        """What an import left for the element's next start."""
        with open(os.path.join(self.kit, "storage", "restored", name + ".json"), encoding="utf-8") as handle:
            return json.load(handle)

    def test_export_takes_what_the_elements_saved_but_not_their_sessions(self):
        self.write_saved("play-history", {"entries": [{"title": "One"}], "webToken": {"token": "secret"}})
        self.write_saved("scrobbler", {"session": {"key": "secret"}, "total": 4})
        self.write_saved("play-history.damaged", {"entries": []})
        out = os.path.join(self.tmp, "all.zip")
        self.assertEqual(self.ampify("export", out).returncode, 0)
        with zipfile.ZipFile(out) as bundle:
            self.assertEqual(json.loads(bundle.read("storage/play-history.json")), {"entries": [{"title": "One"}]})
            self.assertEqual(json.loads(bundle.read("storage/scrobbler.json")), {"total": 4})
            self.assertNotIn("storage/play-history.damaged.json", bundle.namelist())
            self.assertFalse(any(b"secret" in bundle.read(name) for name in bundle.namelist()))

    def test_import_puts_back_what_was_saved_and_can_be_undone(self):
        self.write_saved("play-history", {"entries": ["old"]})
        out = os.path.join(self.tmp, "all.zip")
        self.assertEqual(self.ampify("export", out).returncode, 0)
        self.write_saved("play-history", {"entries": ["old", "new"], "webToken": "mine"})
        result = self.ampify("import", out, "--yes")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.waiting("play-history"), {"entries": ["old"], "webToken": "mine"})

        snapshot = re.search(r"Previous state backed up: ([\w-]+)", result.stdout).group(1)
        self.assertEqual(self.ampify("restore", "--backup", snapshot).returncode, 0)
        self.assertEqual(self.waiting("play-history")["entries"], ["old", "new"])

    def test_import_restarts_the_elements_of_a_running_kernel(self):
        out = self.export_one("demo-live")
        self.assertEqual(self.ampify("import", out, "--yes").returncode, 0)
        with open(os.path.join(self.kit, "reload.txt"), encoding="utf-8") as handle:
            self.assertIn("restart demo-live", handle.read().splitlines()[-1])

    def test_import_keeps_a_newer_copy_of_an_element(self):
        out = self.export_one("demo-newer")
        manifest = os.path.join(self.kit, "extensions", "demo-newer", "manifest.json")
        with open(manifest, encoding="utf-8") as handle:
            content = json.load(handle)
        content["version"] = "9.0.0"
        with open(manifest, "w", encoding="utf-8") as handle:
            json.dump(content, handle)
        result = self.ampify("import", out, "--yes")
        self.assertIn("kept as it is: extension demo-newer (newer here: 9.0.0)", result.stdout)
        with open(manifest, encoding="utf-8") as handle:
            self.assertEqual(json.load(handle)["version"], "9.0.0")

    def test_a_backup_made_by_hand_holds_what_was_saved(self):
        self.write_saved("bookmarks", {"bookmarks": [1]})
        self.assertEqual(self.ampify("backup").returncode, 0)
        name = self.ampify("backup", "list").stdout.split()[0]
        self.write_saved("bookmarks", {"bookmarks": []})
        self.assertEqual(self.ampify("restore", "--backup", name).returncode, 0)
        self.assertEqual(self.waiting("bookmarks"), {"bookmarks": [1]})

    def test_export_replaces_a_file_when_told_to(self):
        out = os.path.join(self.tmp, "taken.zip")
        with open(out, "w", encoding="utf-8") as handle:
            handle.write("busy")
        self.assertEqual(self.ampify("export", out, "--yes").returncode, 0)
        self.assertTrue(zipfile.is_zipfile(out))

    def test_import_refuses_an_archive_that_is_not_an_export(self):
        folder = self.write_element("demo-plain", "extension")
        archive, _ = self.package(folder)
        result = self.ampify("import", archive, "--yes")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not an ampify export", result.stderr)


class Chaining(AmpifyTestCase):
    def test_verbs_without_argument_run_in_order(self):
        result = self.ampify("backup", "apply")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Backup created", result.stdout)
        self.assertLess(result.stdout.index("Backup created"), result.stdout.index("Apple Music picks the changes up"))
        self.assertTrue(os.path.exists(os.path.join(self.kit, "active.txt")))

    def test_chain_stops_at_the_first_failure(self):
        self.write_settings("extensions.fantome.enabled = 1")
        result = self.ampify("apply", "backup")
        self.assertEqual(result.returncode, 1)
        self.assertIn("enabled, but missing from Ampify", result.stderr)
        self.assertIn('"apply" failed', result.stderr)
        self.assertNotIn("Backup created", result.stdout)
        self.assertIn("No backups", self.ampify("backup", "list").stdout)

    def test_version_option_and_launch_chain(self):
        result = self.ampify("--version")
        self.assertEqual(result.returncode, 0)
        self.assertIn("ampify ", result.stdout)
        result = self.ampify("apply", "devtools", "launch", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Inspector would be turned on", result.stdout)
        self.assertIn("ampify_launcher.exe", result.stdout)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "settings.txt")))


class Paths(AmpifyTestCase):
    def test_one_path_per_name(self):
        result = self.ampify("path", "kit")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), self.kit)
        self.assertTrue(self.ampify("path", "settings").stdout.strip().endswith("settings.txt"))
        for name in ("extensions", "themes", "apps", "snippets"):
            self.assertTrue(self.ampify("path", name).stdout.strip().endswith(name))
        self.assertTrue(self.ampify("path", "logs").stdout.strip().endswith("logs"))
        result = self.ampify("path", "invented")
        self.assertEqual(result.returncode, 2)
        self.assertIn("unknown name", result.stderr)

    def test_app_and_prefs_are_found_on_their_own(self):
        for name in ("app", "prefs"):
            result = self.ampify("path", name)
            self.assertIn(result.returncode, (0, 1))
            # A Windows PC may really have Apple Music installed; elsewhere it is never found.
            if os.name != "nt":
                self.assertEqual(result.returncode, 1)
                self.assertIn("not found", result.stderr)
            self.assertNotIn("config", result.stderr, "no setting overrides these paths")

    def test_config_dir_names_the_kit_folder(self):
        result = self.ampify("config", "--dir", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(self.kit, result.stdout)
        self.assertIn("Command:", result.stdout)
        self.assertTrue(os.path.isdir(self.kit))


class Devtools(AmpifyTestCase):
    def test_devtools_switches_the_inspector(self):
        result = self.ampify("devtools")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("inspector.txt", result.stdout)
        self.assertIn("theme.inspect = 1", self.settings_text())
        self.assertEqual(self.ampify("devtools", "off").returncode, 0)
        self.assertIn("theme.inspect = 0", self.settings_text())
        self.assertEqual(self.ampify("devtools", "maybe").returncode, 2)

    def test_devtools_pick_needs_apple_music_in_the_default_folder(self):
        result = self.ampify("devtools", "pick", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("nothing was written", result.stdout)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "pick.txt")))
        # A kit folder of the test is not the default one: there is no Apple Music with Ampify to answer.
        result = self.ampify("devtools", "pick")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Apple Music must be open", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "pick.txt")))

    def test_inspect_tree_prints_the_last_dump(self):
        result = self.ampify("inspect", "--tree")
        self.assertEqual(result.returncode, 1)
        self.assertIn("ampify devtools", result.stderr)
        os.makedirs(os.path.join(self.kit, "logs"))
        with open(os.path.join(self.kit, "logs", "inspector.txt"), "w", encoding="utf-8") as handle:
            handle.write("Window\n  Grid#Racine\n")
        result = self.ampify("inspect", "--tree")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Grid#Racine", result.stdout)


class NewSettings(AmpifyTestCase):
    def test_unknown_key_is_refused_with_the_known_ones(self):
        result = self.ampify("config", "theme.activ", "glass")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown setting: theme.activ", result.stderr)
        self.assertIn("theme.active", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "settings.txt")))

    def test_a_key_not_set_shows_its_default(self):
        result = self.ampify("config", "theme.live_reload")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), "1")
        self.assertIn("default", result.stderr)
        result = self.ampify("config", "remote.port")
        self.assertEqual(result.stdout.strip(), "8974")

    def test_dry_run_is_refused_by_commands_that_would_write(self):
        for args in (("config", "theme.active", "glass"), ("backup",), ("types",)):
            result = self.ampify(*args, "--dry-run")
            self.assertEqual(result.returncode, 2, args)
            self.assertIn("--dry-run", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "settings.txt")))
        self.assertFalse(os.path.exists(os.path.join(self.kit, "backups")))

    def test_a_choice_takes_only_the_values_it_offers(self):
        self.assertEqual(self.ampify("config", "theme.glass", "eco").returncode, 0)
        self.assertEqual(self.ampify("config", "theme.glass", "").returncode, 0)
        refused = self.ampify("config", "theme.glass", "bogus")
        self.assertEqual(refused.returncode, 1)
        self.assertIn("full, balanced, eco", refused.stderr)

    def test_language_takes_a_language_code_only(self):
        for value in ("de", "zh-Hant-TW", ""):
            result = self.ampify("config", "language", value)
            self.assertEqual(result.returncode, 0, value + ": " + result.stderr)
        for value in ("german", "../x"):
            result = self.ampify("config", "language", value)
            self.assertNotEqual(result.returncode, 0, value)
            self.assertIn("language", result.stderr)

    def test_apply_dry_run_writes_nothing(self):
        result = self.ampify("apply", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "active.txt")))

    def test_launch_flags_are_split_and_shown_by_launch(self):
        self.assertEqual(self.ampify("config", "app_launch_flags", '--a "two words').returncode, 1)
        self.assertEqual(self.ampify("config", "app_launch_flags", '--x=1 "--y=two words"').returncode, 0)
        result = self.ampify("launch", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('Arguments for Apple Music (app_launch_flags): --x=1 "--y=two words"', result.stdout)


class TestedVersions(AmpifyTestCase):
    REQUIRED = APPLE["requiredPlayerExports"]

    def write_versions(self, versions, sha=None):
        path = os.path.join(self.tmp, "versions.json")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({"versionsFormat": 1, "playerDll": "AVFoundationCF.dll", "versions": versions}, handle)
        catalog = os.path.join(self.tmp, "catalog.json")
        with open(catalog, "w", encoding="utf-8") as handle:
            json.dump({"catalogVersion": 1, "extensions": [],
                       "versions": {"url": file_url(path), "sha256": sha or sha256_of(path)}}, handle)
        return catalog

    def test_update_writes_the_fully_checked_versions(self):
        catalog = self.write_versions([
            {"version": "1.1600.1.0", "tested": "2026-10-30", "exports": self.REQUIRED},
            {"version": "1.1700.2.0", "tested": "2026-10-30", "exports": self.REQUIRED[:2]},
        ])
        result = self.ampify("versions", "update", *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("ignored    1.1700.2.0", result.stdout)
        text = self.read("versions.txt")
        self.assertTrue(text.startswith("ampify-versions 1\n"))
        self.assertIn("1.1600.1.0\n", text)
        self.assertNotIn("1.1700.2.0", text)
        listing = self.ampify("versions").stdout
        self.assertIn("1.1540.23042.0", listing)
        self.assertIn("1.1600.1.0", listing)
        self.assertIn("versions.txt", listing)

    def test_wrong_checksum_writes_nothing(self):
        catalog = self.write_versions([{"version": "1.1600.1.0", "tested": "2026-10-30", "exports": self.REQUIRED}],
                                      sha="0" * 64)
        result = self.ampify("versions", "update", *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 1)
        self.assertIn("SHA-256 differs", result.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "versions.txt")))

    def test_notice_dry_run_prints_the_text_for_an_untested_version_and_for_safe_mode(self):
        self.write_settings("language = en")
        version = self.ampify("notice", "version", "1.9999.1.0", "--dry-run")
        self.assertEqual(version.returncode, 0, version.stderr)
        self.assertIn("Ampify is off for now", version.stdout)
        self.assertIn("not checked yet", version.stdout)
        safe = self.ampify("notice", "safe-mode", "--dry-run")
        self.assertEqual(safe.returncode, 0, safe.stderr)
        self.assertIn("Ampify skipped this start", safe.stdout)
        self.assertFalse(os.path.exists(os.path.join(self.kit, "versions.txt")))

    def test_notice_for_wrong_exports_never_promises_a_restart(self):
        self.write_settings("language = en")
        result = self.ampify("notice", "exports", "1.1540.23042.0", "--dry-run")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("does not support yet", result.stdout)
        self.assertNotIn("nearly back", result.stdout)

    def test_notice_needs_a_cause(self):
        for args in (("notice",), ("notice", "version"), ("notice", "weather")):
            result = self.ampify(*args, "--dry-run")
            self.assertEqual(result.returncode, 2, args)
            self.assertIn("notice takes", result.stderr)

    def test_catalog_without_versions_is_reported(self):
        catalog = self.write_catalog([])
        result = self.ampify("versions", "update", *self.catalog_option(catalog))
        self.assertEqual(result.returncode, 1)
        self.assertIn("does not publish a list of versions", result.stderr)

    def test_malformed_list_is_ignored(self):
        os.makedirs(self.kit)
        with open(os.path.join(self.kit, "versions.txt"), "w", encoding="utf-8") as handle:
            handle.write("ampify-versions 1\n1.1600.1.0\nn'importe quoi\n")
        listing = self.ampify("versions", "list")
        self.assertEqual(listing.returncode, 0, listing.stderr)
        self.assertNotIn("1.1600.1.0", listing.stdout)
        self.assertIn("ignored", listing.stdout)


class KitRelease(AmpifyTestCase):
    make_release = KitUpdate.make_release

    @needs_apple_music_closed
    def test_install_kit_takes_an_older_version(self):
        release = self.make_release("0.0.9")
        install_dir = os.path.join(self.tmp, "install")
        os.makedirs(install_dir)
        result = self.ampify("install-kit", "0.0.9", "--apply", "--release-url", file_url(release),
                          "--install-dir", install_dir)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("is older than the installed one", result.stdout)
        with open(os.path.join(install_dir, "ampify.exe"), encoding="utf-8") as handle:
            self.assertEqual(handle.read(), "ampify.exe 0.0.9")

    def test_install_kit_check_and_wrong_version(self):
        release = self.make_release("9.9.9")
        result = self.ampify("install-kit", "v9.9.9", "--check", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("ampify install-kit 9.9.9", result.stdout)
        result = self.ampify("install-kit", "1.2.3", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 1)
        self.assertIn("not version 1.2.3", result.stderr)
        self.assertEqual(self.ampify("install-kit", "latest").returncode, 1)
        self.assertEqual(self.ampify("install-kit").returncode, 2)

    def test_install_kit_without_apply_says_how_to_finish(self):
        release = self.make_release("0.0.8")
        result = self.ampify("install-kit", "0.0.8", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("ampify install-kit 0.0.8 --apply", result.stdout)


class KitUpdateNotice(AmpifyTestCase):
    make_release = KitUpdate.make_release

    def cache_path(self):
        return os.path.join(self.kit, "cache", "kit-update.txt")

    def test_no_check_unless_enabled(self):
        release = self.make_release("9.9.9")
        result = self.ampify("list", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("is available", result.stderr)
        self.assertFalse(os.path.exists(self.cache_path()))

    def test_notice_is_printed_once_checked_and_then_cached(self):
        release = self.make_release("9.9.9")
        self.write_settings("check_kit_update = 1")
        result = self.ampify("list", "--release-url", file_url(release))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("version 9.9.9 of Ampify is available", result.stderr)
        self.assertTrue(os.path.exists(self.cache_path()))

        os.remove(release)  # a second check would fail: the notice must come from the cache
        result = self.ampify("apply", "--release-url", file_url(release))
        self.assertIn("9.9.9", result.stderr)

        result = self.ampify("path", "kit", "--release-url", file_url(release))
        self.assertNotIn("is available", result.stderr)
        self.assertEqual(result.stdout.strip(), self.kit)

    def test_old_cache_is_checked_again(self):
        release = self.make_release("0.0.1")
        self.write_settings("check_kit_update = 1")
        os.makedirs(os.path.dirname(self.cache_path()), exist_ok=True)
        with open(self.cache_path(), "w", encoding="utf-8") as handle:
            handle.write("checked=0\nlatest=9.9.9\n")
        result = self.ampify("doctor", "--release-url", file_url(release))
        self.assertNotIn("is available", result.stderr)
        with open(self.cache_path(), encoding="utf-8") as handle:
            self.assertIn("latest=0.0.1", handle.read())


if __name__ == "__main__":
    unittest.main()
