---
title: Testing
description: Ampify's unit tests, the Windows bench that runs inside Apple Music, a test pass on a PC and debugging tools.
---

# Testing

Unit tests cover the portable code ([commands](building.md#tests)). What happens inside Apple Music needs the Windows
bench, and sound and looks need a real PC.

## CI

`.github/workflows/ci.yml` runs on each push to `dev` that touches code, docs, scripts or the bench, and by hand. A new
push cancels the run in progress.

| Job | What it does |
|---|---|
| What changed | A push of only `docs/`, `tools/` or top-level `.md` files skips the Windows jobs |
| Unit tests (Linux) | `ampify_tests`, Python and Node tests, linter |
| Unit tests (Windows, MSVC) | `ampify_tests` |
| Build the release and bench kits | The two MSVC kits with XAML |
| Bench (groups 1 to 6) | The bench cases, dealt over six runners by `bench/windows/shards.sh` |

The bench results are in the job summary and an artifact: `report.md`, `results.json`, `winget.log`, logs and
screenshots.

## Write a unit test

`tests/test.hpp` gives `TEST_CASE`, `CHECK`, `CHECK_NEAR`, `REQUIRE` (ends the case on failure) and `SKIP(reason)`.
Windows-only tests go in `tests/win/`, data in `tests/data/`.

| Helper in `tests/support.hpp` | Use |
|---|---|
| `ScratchDir` | An empty folder, removed with the object |
| `ManifestSpec`, `ElementFolder`, `WriteElement` | An element folder with its manifest |
| `ElementFixture<H>` | Elements running against a host `H` |
| `KernelFixture`, `KitFixture` | The loader over a kit folder |
| `LanguageScope` | Changes the language, then restores it |
| `Sine`, `Stereo`, `Clicks`, `ToneWithClicks` | Test signals |

See also `fake_host.hpp`, `service_host.hpp`, `pump.hpp` and `replay_support.hpp`.

## Run the bench

> Never on a PC where you use Apple Music: the bench kills it and empties `%USERPROFILE%\Ampify\logs` and `state.txt`.

```powershell
pwsh -File bench\windows\run-bench.ps1 -KitRoot <folder with release\ and bench\> -RepoRoot <repository> -OutputRoot <folder>
```

Options: `-Only <id>,...`, `-SkipInstall`, `-CasesDir` (another case folder, relative to the script).
`scripts/bench-kit.ps1` lays out the kit folder.

| Status | Meaning |
|---|---|
| `PASS` | Verified |
| `FAIL` | Does not work; the job fails |
| `INFO` | A finding with no verdict |
| `SKIP` | Impossible on this runner, with the reason |

- If Apple Music does not install, its cases are skipped and the job stays green: read the summary and `winget.log`.
- Six cases of `65-ui-features.ps1` and `66-ui-release.ps1` need no Apple Music. They check settings and elements, not
  looks.
- `ui-inspector` opens no page, so it reports lyrics, queue and full-screen names as not found.

## Add a bench case

Cases are `bench/windows/cases/NN-name.ps1`, run in name order.

```powershell
# What the case checks, in one sentence.

Register-Case -Id 'my-case' -Title 'Sentence that says what is checked' -Requires 'apple-music', 'kit:bench' -Action {
    param($Ctx)

    Reset-KitState
    $launcher = Join-Path $script:BenchKitRoot 'bench\ampify_launcher.exe'
    $launcherProcess = Start-Launcher -LauncherPath $launcher

    $launched = Wait-Journal -FileName 'launcher.log' -Text 'Apple Music started' -TimeoutSeconds 120
    Add-Check -Ctx $Ctx -Name 'Apple Music started' -Passed $launched

    Close-AppleMusic | Out-Null
    Add-Check -Ctx $Ctx -Name 'launcher stopped' -Passed ($launcherProcess.WaitForExit(15000))
}
```

| `-Requires` | Needs |
|---|---|
| `apple-music` | Apple Music installed |
| `apple-account` | A signed-in account (`AMPIFY_SIGNED_IN=true`) |
| `kit:release`, `kit:bench`, `kit:ui`, `kit:cli` | That part of the kit; missing, the case fails |

- Keep the line starting with `Register-Case -Id '`: `shards.sh` reads ids from it.
- Start with `Reset-KitState`, end with `Close-AppleMusic`, and give every program a timeout.
- Call `Clear-FirstRun` after "Apple Music started" if you wait for the interface.
- Cases run in strict mode: check that a registry property exists before reading it.
- Shared code goes in `lib/harness.ps1` or `lib/ui.ps1`, never in another case.
- `Add-Check` records PASS or FAIL, `Add-Info` a finding, `Add-Skip` a skip.
- A new executable must be added to `scripts/bench-kit.ps1`.

## Signed-in bench

`bench/windows/live/` plays music in a signed-in Apple Music, with a subscription. No workflow runs it. Use
`run-bench.ps1 -CasesDir live\cases`, or `scripts\listen-test.ps1`, which plays one stereo and one Atmos song with the
leveler and writes `results\report.md` (`-Storefront`, `fr` by default). Build both variants first. Without a sound
card, `audio-output` needs VB-CABLE or Scream.

Traps when scripting Apple Music:

- Find controls by AutomationId, the same in every language. Ctrl+, opens Settings.
- UI Automation's Invoke throws on a disabled element; transport buttons are disabled until a track is loaded.
- Several forced kills can stop the library from opening (error 9039). A normal start and close fixes it.
- An Alt press shows access keys, which swallow the next keys.
- For a mouse drag, send absolute `mouse_event` moves.
- Use `pwsh` (PowerShell 7): the scripts are UTF-8 without a BOM.

## Test pass on a PC

You need Apple Music signed in, sound, and a few Dolby Atmos songs.

1. Close Apple Music and install Ampify.
2. Open Apple Music: the sidebar ends with "Ampify", and Settings has an "Ampify" row. Screenshot that page.
3. In the Marketplace, use Glass, then Artwork with a song playing, then "Restore Apple Music's look".
4. Turn on the Atmos leveler, play one stereo and three Atmos songs 30 seconds each: loudness stays about the same.
5. `ampify restore`, restart: no Ampify entry. `ampify apply`, restart: it is back.
6. Uninstall, keep the settings: Apple Music works as before.

Send `ampify report` (the logs, masked), the screenshots and what looked wrong.

| Log | Should show |
|---|---|
| `attach.log` (or `background.log`, `launcher.log`) | Version found, 5 exports recognized, kernel loaded |
| `AppleMusic.log` | Kernel loaded, extension host ready, "Healthy after 8 s" |
| `AMPLibraryAgent.log` | A LUFS line per song; Atmos within 1 LU of the stereo target |

To test safe mode, close Apple Music, set `unhealthy_launches = 2` in `state.txt` and open it.

## Debugging

| Need | How |
|---|---|
| Find an element's name, or why a rule misses | `ampify devtools` writes `logs\inspector.txt` and `.json` ([offline bench](offline-bench.md)) |
| Screenshot without focus | `PrintWindow` with `PW_RENDERFULLCONTENT`, from a DPI-aware process |
| Drive Apple Music | UI Automation ids: `Sidebar_Home`, `LyricsToggleButton`, `TransportControl_PlayPauseStop`, `MoreButton`. Invoke on a row plays it |
| Check a song notification | `%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db` |
| A kernel crash | Event Viewer > Application > "Application Error", then resolve the offset |

```powershell
& "${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe" -z build-msvc\bench\ampify_kernel.dll `
    -y build-msvc\bench -c "ln ampify_kernel+0x13a1d; q"
```

Keep the build that crashed: a later one moves the code. Dumps are in `%LOCALAPPDATA%\CrashDumps`.

## Coverage

Adjust the path to your Visual Studio version:

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\Extensions\Microsoft\CodeCoverage.Console\Microsoft.CodeCoverage.Console.exe" collect --output coverage.cobertura.xml --output-format cobertura --nologo build-msvc\release\ampify_tests.exe
```
