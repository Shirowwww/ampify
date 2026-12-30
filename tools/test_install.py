"""scripts/install.ps1 in Windows PowerShell 5.1, as `irm ... | iex` runs it: in the session of the person who typed the
line. The downloads and the installer are stubs, everything stays in a temporary folder. Run with: python -m unittest
test_install (in tools/)."""

import json
import os
import shutil
import subprocess
import tempfile
import unittest

SCRIPT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts", "install.ps1"))
POWERSHELL = shutil.which("powershell.exe") if os.name == "nt" else None
BLOCKED_BY_POLICY = 4551  # Windows' error when Smart App Control refuses a program

# name: the temporary folder's name, what the network does, the installer's exit code.
CASES = {
    "plain": ("plain", "answers", 0),
    "accents": ("l'\u00e9t\u00e9 d'Ana\u00efs", "answers", 0),
    "brackets": ("a b [1]", "answers", 0),
    "cut": ("cut", "is cut", 0),
    "offline": ("offline", "is down", 0),
    "open": ("open", "answers", 3),
    "blocked": ("blocked", "answers", "blocked"),
}

HARNESS = r"""
param([string]$Base)
$cases = [IO.File]::ReadAllText("$Base\cases.json") | ConvertFrom-Json
[void][IO.Directory]::CreateDirectory("$Base\package")
Add-Type -OutputType ConsoleApplication -OutputAssembly "$Base\package\ampify_setup.exe" -TypeDefinition @'
using System;
class Setup {
    static int Main() {
        System.IO.File.WriteAllText(Environment.GetEnvironmentVariable("STUB_MARK"), "ran");
        return int.Parse(Environment.GetEnvironmentVariable("STUB_CODE"));
    }
}
'@
Compress-Archive -LiteralPath "$Base\package\ampify_setup.exe" -DestinationPath "$Base\package.zip"
$global:Package = [IO.File]::ReadAllBytes("$Base\package.zip")
$global:Digest = (Get-FileHash -LiteralPath "$Base\package.zip").Hash
$name = 'ampify-9.9.9-windows-x64.zip'

# GitHub's API answers 60 requests an hour for one address: behind the address of a school or an office, it refuses.
function global:Invoke-RestMethod { throw 'API rate limit exceeded' }
function global:Invoke-WebRequest($Uri, $OutFile, [switch]$UseBasicParsing) {
    if ($Network -eq 'is down') { throw 'no network' }
    $releases = 'https://github.com/Shirowwww/ampify/releases'
    if ($Uri -eq "$releases/latest/download/SHA256SUMS.txt") { return [pscustomobject]@{ Content = "$Digest *$name`n" } }
    if ($Uri -ne "$releases/download/v9.9.9/$name") { throw "$Uri not found" }
    $size = if ($Network -eq 'is cut') { 100 } else { $Package.Length }
    [IO.File]::WriteAllBytes($OutFile, $Package[0..($size - 1)])
}
function Block-Programs {
    function global:Start-Process {
        throw "This command cannot be run due to the error: $((New-Object ComponentModel.Win32Exception BLOCKED).Message)."
    }
}

$ErrorActionPreference = 'Continue'
$ProgressPreference = 'Continue'
$found = @{}
foreach ($case in $cases) {
    $env:TEMP = $env:TMP = "$Base\$($case.folder)"
    [void][IO.Directory]::CreateDirectory($env:TEMP)
    $env:STUB_MARK = "$Base\$($case.name).ran"
    $env:STUB_CODE = $case.outcome
    $global:Network = $case.network
    if ($case.outcome -eq 'blocked') { Block-Programs }
    $said = Invoke-Expression ([IO.File]::ReadAllText($env:INSTALL_SCRIPT)) *>&1 | Out-String -Width 4000
    $found[$case.name] = @{ said = $said; ran = [IO.File]::Exists($env:STUB_MARK)
                            left = [IO.Directory]::GetFileSystemEntries($env:TEMP).Count }
}
$found['session'] = @{ errors = "$ErrorActionPreference"; progress = "$ProgressPreference" }
[IO.File]::WriteAllText("$Base\found.json", ($found | ConvertTo-Json))
""".replace("BLOCKED", str(BLOCKED_BY_POLICY))


@unittest.skipUnless(POWERSHELL, "Windows PowerShell is needed")
class InstallLine(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        base = tempfile.mkdtemp(prefix="ampify-install-test-")
        cls.addClassCleanup(shutil.rmtree, base, ignore_errors=True)
        cases = [{"name": name, "folder": folder, "network": network, "outcome": outcome}
                 for name, (folder, network, outcome) in CASES.items()]
        with open(os.path.join(base, "cases.json"), "w", encoding="utf-8") as handle:
            json.dump(cases, handle)
        harness = os.path.join(base, "harness.ps1")
        with open(harness, "w", encoding="utf-8") as handle:
            handle.write(HARNESS)
        # PowerShell 7 hands down its own module path, with which Windows PowerShell finds neither Get-FileHash nor its zip.
        session = {key: value for key, value in os.environ.items() if key.upper() != "PSMODULEPATH"}
        run = subprocess.run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", harness, base],
                             env={**session, "INSTALL_SCRIPT": SCRIPT, "NO_COLOR": "1", "AMPIFY_VERSION": ""},
                             capture_output=True, timeout=300)
        found = os.path.join(base, "found.json")
        if not os.path.exists(found):
            raise AssertionError(run.stdout.decode(errors="replace") + run.stderr.decode(errors="replace"))
        with open(found, encoding="utf-8") as handle:
            cls.found = json.load(handle)

    def assert_installed(self, case):
        self.assertIn("Ampify 9.9.9 is installed", self.found[case]["said"])
        self.assertTrue(self.found[case]["ran"], "the installer ran")

    def assert_refused(self, case, reason):
        self.assertIn("Ampify was not installed", self.found[case]["said"])
        self.assertIn(reason, self.found[case]["said"])

    def test_it_installs_from_any_temporary_folder(self):
        for case in ("plain", "accents", "brackets"):
            with self.subTest(case):
                self.assert_installed(case)

    def test_it_runs_nothing_when_the_download_is_cut_or_the_network_is_down(self):
        self.assert_refused("cut", "does not match its SHA-256")
        self.assert_refused("offline", "no network")
        self.assertFalse(self.found["cut"]["ran"] or self.found["offline"]["ran"])

    def test_it_says_that_apple_music_is_open(self):
        self.assert_refused("open", "Apple Music is open")

    def test_it_explains_smart_app_control_in_any_language_of_windows(self):
        self.assert_refused("blocked", "Smart App Control")

    def test_it_leaves_no_file_behind(self):
        self.assertEqual({case: self.found[case]["left"] for case in CASES}, dict.fromkeys(CASES, 0))

    def test_it_leaves_the_session_as_it_was(self):
        self.assertEqual(self.found["session"], {"errors": "Continue", "progress": "Continue"})


if __name__ == "__main__":
    unittest.main()
