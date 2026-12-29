# Builds the kit with MSVC on a Windows PC, XAML included, the same way as the CI jobs.
# Needs Visual Studio 2022 (C++ workload, Windows SDK) and CMake; Ninja comes with Visual Studio.
#
#   pwsh -File scripts\build-msvc.ps1            release build (to ship) in build-msvc\release
#   pwsh -File scripts\build-msvc.ps1 -Bench     bench build (any Apple Music version, never ship) in build-msvc\bench
#   pwsh -File scripts\build-msvc.ps1 -Target ampify_tests   one target only, e.g. while Apple Music holds the kernel
#
# The WinUI 1.8 metadata (NuGet) and the C++/WinRT projection are made once, in build-msvc\winrt-gen; later runs only
# compile what changed (a few seconds to a minute).
param([switch]$Bench, [string]$Target)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build-msvc'
New-Item -ItemType Directory -Force -Path $out | Out-Null

# 1. Visual Studio environment (cl.exe, the SDK, ninja) for this process.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
if (-not $vs) { throw 'Visual Studio not found ("Desktop development with C++" workload)' }
foreach ($line in (cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set")) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
}

# 2. WinUI 1.8 metadata and the C++/WinRT projection, made by the script the CI uses too.
$gen = Join-Path $out 'winrt-gen'
if (-not (Test-Path -LiteralPath (Join-Path $gen 'winrt\Microsoft.UI.Xaml.h'))) {
    & (Join-Path $PSScriptRoot 'msvc-winui.ps1') -Work $out -Projection $gen
}

# 3. Configure once, then build what changed.
# Ninja learns which headers a file includes from cl's "Note: including file:" lines, matched byte for byte against the
# prefix CMake recorded when it configured. cl writes them in the console's code page, and a localized Visual Studio
# puts non-ASCII characters in them (a no-break space in French): UTF-8 for every run, since CMake 4.3 cannot configure
# a new folder under the OEM code page (its try_compile writes no rules.ninja), and a build folder whose prefix differs
# from what cl writes now is configured again, or a changed header would rebuild nothing.
function Get-ShowIncludesPrefix {
    $probe = Join-Path $out 'showincludes.cpp'
    $answer = Join-Path $out 'showincludes.txt'
    Set-Content -LiteralPath $probe -Value '#include <cstddef>' -Encoding ascii
    cmd /c "cl /nologo /showIncludes /Zs `"$probe`" > `"$answer`" 2>&1"
    $bytes = [IO.File]::ReadAllBytes($answer)
    Remove-Item -LiteralPath $probe, $answer
    $start = [Array]::IndexOf($bytes, [byte]10) + 1
    for ($i = $start; $i -lt $bytes.Length - 2; $i++) {
        if ($bytes[$i + 1] -eq [byte][char]':' -and $bytes[$i + 2] -eq [byte][char]'\') { return $bytes[$start..($i - 1)] }
    }
    return $null
}

# CMake can read cl's UTF-8 in the OEM code page and record a prefix cl never writes: every build then configured again
# and compiled everything. What cl writes goes in its place, in the rules and in what CMake keeps for the next ones.
function Repair-ShowIncludesPrefix([string]$folder, [byte[]]$prefix) {
    $latin1 = [Text.Encoding]::GetEncoding(28591)
    $files = @(Join-Path $folder 'CMakeFiles\rules.ninja') + @(Get-ChildItem -Path (Join-Path $folder 'CMakeFiles\*\CMakeC*Compiler.cmake')).FullName
    $line = [regex]::Match($latin1.GetString([IO.File]::ReadAllBytes($files[0])), 'msvc_deps_prefix = ([^\r\n]*)')
    $wanted = $latin1.GetString($prefix)
    if (-not $line.Success -or $line.Groups[1].Value -eq $wanted) { return }
    foreach ($file in $files) {
        $text = $latin1.GetString([IO.File]::ReadAllBytes($file)).Replace($line.Groups[1].Value, $wanted)
        [IO.File]::WriteAllBytes($file, $latin1.GetBytes($text))
    }
}

$build = Join-Path $out ($(if ($Bench) { 'bench' } else { 'release' }))
$benchFlag = if ($Bench) { 'ON' } else { 'OFF' }
$consoleEncoding = [Console]::OutputEncoding
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
try {
    $rules = Join-Path $build 'CMakeFiles\rules.ninja'
    $expected = Get-ShowIncludesPrefix
    if ($expected -and (Test-Path -LiteralPath $rules)) {
        $key = [Text.Encoding]::ASCII.GetBytes('msvc_deps_prefix = ')
        $text = [IO.File]::ReadAllBytes($rules)
        $latin1 = [Text.Encoding]::GetEncoding(28591)
        $at = $latin1.GetString($text).IndexOf($latin1.GetString($key))
        $recorded = if ($at -ge 0) { $latin1.GetString($text, $at + $key.Length, $expected.Length) } else { '' }
        if ($recorded -ne $latin1.GetString([byte[]]$expected)) {
            Write-Host "Reconfiguring ${build}: its compiler message prefix differs from what cl writes in this console"
            Remove-Item -LiteralPath (Join-Path $build 'CMakeCache.txt'), (Join-Path $build 'CMakeFiles'), (Join-Path $build 'build.ninja') -Recurse -Force
        }
    }
    # A Visual Studio update replaces the toolset's folder: the cached compiler no longer exists and every compile fails.
    $cache = Join-Path $build 'CMakeCache.txt'
    if (Test-Path -LiteralPath $cache) {
        $compiler = Select-String -LiteralPath $cache -Pattern '^CMAKE_CXX_COMPILER:\w+=(.+)$' | Select-Object -First 1
        if ($compiler -and -not (Test-Path -LiteralPath $compiler.Matches[0].Groups[1].Value)) {
            Write-Host "Reconfiguring ${build}: its compiler is gone (Visual Studio was updated)"
            Remove-Item -LiteralPath $cache, (Join-Path $build 'CMakeFiles'), (Join-Path $build 'build.ninja') -Recurse -Force
        }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $build 'build.ninja'))) {
        cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl `
            -DAMPIFY_XAML=ON "-DAMPIFY_BENCH=$benchFlag" -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded "-DAMPIFY_WINAPPSDK_INCLUDE=$gen"
        if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
        if ($expected) { Repair-ShowIncludesPrefix $build $expected }
    }
    $only = if ($Target) { @('--target', $Target) } else { @() }
    cmake --build $build @only
    if ($LASTEXITCODE -ne 0) { throw 'build failed' }
} finally {
    [Console]::OutputEncoding = $consoleEncoding
}
Write-Host "Ready: $build (ampify_launcher.exe, ampify_kernel.dll, ampify.exe)"
