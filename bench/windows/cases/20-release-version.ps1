# Release build (the one that ships): the kernel is injected in any Apple Music whose player has what it needs, tested
# or not, and the app stays healthy. The reason logged says whether the installed version was tested (facts/apple.json).

Register-Case -Id 'release-version' -Title 'Release build: injection on a matching version' -Requires 'apple-music', 'kit:release' -Action {
    param($Ctx)

    $launcher = Join-Path $script:BenchKitRoot 'release\ampify_launcher.exe'

    $version = $script:AppleMusicVersion
    # Every build of a tested family (same first two numbers) is said tested; any other one "not tested yet".
    $family = ($version -split '[.]')[0..1] -join '.'
    $tested = @($script:KnownVersions | Where-Object { (($_ -split '[.]')[0..1] -join '.') -eq $family }).Count -gt 0
    Add-Info -Ctx $Ctx -Name 'installed version' -Detail "$version (tested: $tested)"
    $said = if ($tested) { "family $family tested" } else { 'not tested yet, its player matches' }

    Reset-KitState
    $since = Get-Date
    $launcherProcess = Start-Launcher -LauncherPath $launcher

    $verdict = Wait-Journal -FileName 'launcher.log' -Text "version $version" -TimeoutSeconds 60
    Add-Check -Ctx $Ctx -Name 'launcher: version read from the package' -Passed $verdict
    if (-not $verdict) { return }

    Add-Check -Ctx $Ctx -Name 'launcher: kernel injected' `
        -Passed (Test-JournalContains -FileName 'launcher.log' -Text "version $version ($said): kernel injected")

    $launched = Wait-Journal -FileName 'launcher.log' -Text $script:LogPhrase.AppleMusicStarted -TimeoutSeconds 120
    Add-Check -Ctx $Ctx -Name 'Apple Music started by the launcher' -Passed $launched
    $kernelLoaded = Wait-Journal -FileName 'AppleMusic.log' -Text 'Kernel loaded in AppleMusic.exe' -TimeoutSeconds 60
    Add-Check -Ctx $Ctx -Name 'AppleMusic.log: kernel loaded in AppleMusic.exe' -Passed $kernelLoaded

    if ($launched) {
        Start-Sleep -Seconds 20
        $kernel = Get-KernelState -ProcessName 'AppleMusic'
        Add-Check -Ctx $Ctx -Name 'ampify_kernel.dll present in AppleMusic.exe' `
            -Passed ($kernel.Processes -gt 0 -and $kernel.Loaded -eq $kernel.Processes) `
            -Detail "processes: $($kernel.Processes), with the kernel: $($kernel.Loaded), unreadable: $($kernel.Unreadable)"
        Save-Screenshot -Ctx $Ctx -Name 'apple-music-release' | Out-Null
    }

    $closed = Close-AppleMusic
    $exited = $launcherProcess.WaitForExit(15000)
    Add-Check -Ctx $Ctx -Name 'launcher: stops when Apple Music closes' -Passed ($closed -and $exited)
    $crashes = @(Get-AppCrashEvents -Since $since)
    Add-Check -Ctx $Ctx -Name 'no Apple Music crash' -Passed ($crashes.Count -eq 0) `
        -Detail "$($crashes.Count) event(s): $(Format-CrashEvents -Events $crashes)"
}
