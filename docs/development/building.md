---
title: Building and packaging
description: Build Ampify for Windows from source, run the tests, try a build in Apple Music and make the release zip.
---

# Building and packaging

Build with one PowerShell script, then test. Only the Windows parts need Windows.

## Windows build

You need Visual Studio 2022 or later (C++ desktop workload, Windows SDK) and CMake. Close Apple Music first: a loaded
kernel locks the DLL.

```powershell
pwsh -File scripts\build-msvc.ps1                        # release build into build-msvc\release
pwsh -File scripts\build-msvc.ps1 -Bench                 # bench build into build-msvc\bench
pwsh -File scripts\build-msvc.ps1 -Target ampify_tests   # one target only
```

The script downloads the WinUI 1.8 metadata once, generates the C++/WinRT projection and builds with Ninja. It builds
the tests but does not run them.

Targets: `ampify_kernel`, `ampify_launcher`, `ampify_setup`, `ampify`, `ampify_tests`.

| CMake option | Default | Effect |
|---|---|---|
| `AMPIFY_BUILD_TESTS` | `ON` | Builds `ampify_tests` and adds the `ctest` entries `ampify_tests` and `ampify_tools` |
| `AMPIFY_BENCH` | `OFF` | Counts any Apple Music version as tested. Never distribute this build |
| `AMPIFY_XAML` | `OFF` | Theme backend and native interface. Needs `AMPIFY_WINAPPSDK_INCLUDE` |

## Tests

```powershell
python tools/run_tests.py             # every test, on all cores
python tools/run_tests.py --repeat 5  # five times over, to catch a test that fails now and then
npm run lint:js                       # oxlint
```

It runs the C++ tests, the Node ones (example extensions, Marketplace page, AutoMix) and the Python ones (validator,
`pack.py`, facts, command line), and exits 0 when all of them pass. To run a part of them:

```powershell
build-msvc\release\ampify_tests.exe Lyrics Settings_   # the C++ cases whose name holds one of these
build-msvc\release\ampify_tests.exe --slowest=20       # all of them, then the 20 slowest
npm run test:js                                        # example extensions and the Marketplace page
$env:AMPIFY_BIN = "$PWD\build-msvc\release\ampify.exe"
cd tools; python -m unittest test_cli.Marketplace      # one class of a Python file
```

Everything except `src/win`, the kernel, the launcher and the installer also builds on Linux or WSL:

```bash
cmake -S . -B build -G Ninja && cmake --build build --target ampify_tests ampify
python3 tools/run_tests.py
```

To run the quick tests before each push: `git config core.hooksPath scripts/hooks`.

The catalog tests run only when a clone of `ampify-catalog` sits next to this one, or where `AMPIFY_CATALOG` points.

## Run a build

`ampify launch` or `build-msvc\bench\ampify_launcher.exe` starts Apple Music with the kernel. Logs are in
`%USERPROFILE%\Ampify\logs\`: `launcher.log` or `background.log`, `attach.log`, `AppleMusic.log`,
`AMPLibraryAgent.log`.

To lay out the kit and run one bench case ([Testing](testing.md)):

```powershell
pwsh -File scripts\bench-kit.ps1
pwsh -File bench\windows\run-bench.ps1 -KitRoot build-msvc\kit -Only <case> -SkipInstall
```

## Folders

| Folder | Content |
|---|---|
| `src/core/` | Portable C++, one folder per area (`base/`, `kit/`, `extensions/`, `theme/`, `audio/`...) |
| `src/win/` | Windows code, one folder per area (`xaml/`, `ui/`, `theme/`, `player/`, `system/`...) |
| `src/kernel/`, `src/launcher/`, `src/setup/`, `src/cli/` | The kernel, the launcher, the installer, `ampify.exe` |
| `themes/`, `extensions/`, `apps/`, `examples/` | Shipped elements and examples |
| `tests/` | C++ tests, same areas as `src/`; `tests/win/` for Windows only, `tests/data/` for test data |
| `bench/windows/`, `scripts/`, `tools/` | The Windows bench; build and packaging scripts; validator, packer, their tests |
| `schemas/`, `facts/`, `cmake/`, `vendor/` | JSON schemas, fact files, CMake lists, third-party code (unchanged) |

## Facts files

| File | Changes when | Content |
|---|---|---|
| `facts/release.json` | A release or a rename | Version, API version, folders, binary names, shipped elements, languages |
| `facts/whats_new.json` | A release | What the panel shown after an update puts forward, in every language |
| `facts/apple.json` | Apple ships a build | Package, processes, tested builds, needed exports, `protectedModules` (no hook may touch them) |

CMake turns them into headers. `scripts/install.ps1` keeps its own copies, checked by `tools/test_facts.py`.

## Adding things

| To add | Do this |
|---|---|
| A source file | List it in `cmake/sources/<package>.cmake` with `list(APPEND ...)`, never `set()` |
| An API module | See [CONTRIBUTING.md](../../CONTRIBUTING.md#add-an-api-module) |
| A built-in layout | A `.css` file in `src/core/theme/layouts/`, its name in `AMPIFY_LAYOUT_NAMES` (`cmake/layouts.cmake`). Under 16000 bytes, the MSVC string limit |
| A setting in a release | Mark it `Since(...)` in `src/core/base/settings_catalog.cpp` for the "New" badge |

## What's new after an update

Once after an update, the kernel shows the highlights of the release and of those the person skipped, eight at most, then
their `CHANGELOG.md` sections (`## X.Y.Z (date)`) under **All changes**. No section, no panel. Every release has highlights,
one for a small fix: `tools/test_whats_new.py` fails, and `scripts/package.sh` makes no package, when
`facts/whats_new.json` or `CHANGELOG.md` has nothing for the version in `facts/release.json`.

The list of all changes shows the first sentence of each item in bold, or what comes before its first colon, and the rest
under it. Say what changed there, in 120 characters at most.

```bash
python tools/whats_new.py new 2.1.0   # adds the release, with drafts from the top of CHANGELOG.md
python tools/whats_new.py try         # shows it in the installed Ampify: Settings > Ampify > See what's new
python tools/whats_new.py check       # the release is there, every language filled, texts that fit, known pictures
```

Each one has a title, a text and a picture: the release's cover, a number that counts, tiles, a chart, a song's card, a
small Apple Music that changes its look, or an icon.
The head of the tool lists what each picture takes.

## Packaging

```bash
bash scripts/package.sh --msvc build-msvc/kit
```

It needs `python3` and refuses a bench build. It writes `dist/ampify-<version>-windows-x64.zip` and
`dist/SHA256SUMS.txt`, the two files a GitHub release must have for `ampify update` and `scripts/install.ps1`.
Options: `--out <dir>`, `--commit <sha>`.

The install line reads `scripts/install.ps1` from `main` and installs the latest GitHub release. Binaries are not code-signed.
