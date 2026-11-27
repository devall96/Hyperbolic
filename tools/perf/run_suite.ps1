<#
Hyperbolic frame-time suite. Windowed, real presents, scripted input.

For each game: two cold starts (the runtime's recomp_cache cleared first) and
two warm starts. Every run replays that game's route (tools/perf/make_trace.py)
from power-on with a fresh scratch save: boot and logos, menus, opening scenes
and dialogue, then walking and attacking in the first area. Every presented
frame's phase timing goes to a CSV (GBARECOMP_FRAME_PHASE), with DWM present
cadence beside it (GBARECOMP_PRESENT_CADENCE). tools/perf/frametime_report.py
turns the CSVs into 1% and 0.1% lows, frame-time percentiles, hitch counts
(over 25, 33, 50 and 100 ms), stutter and pacing, per segment, and compares
with the game's baseline (tools/perf/baseline_<game>.json).

Other programs running at the same time make the numbers noisier. Re-run a
suite when a hitch does not repeat.

  powershell -NoProfile -ExecutionPolicy Bypass -File tools\perf\run_suite.ps1 -Game buu [-Label name] [-SaveBaseline]
  ... -Game all                       all three games
  ... -Game all -Widescreen           with each game's adaptive widescreen switched on
                                      (mods\state.toml is put back afterwards)
  ... -Game buu -Standalone -Exe <path to a standalone port's exe>
                                      the same route on one of mstan's standalone
                                      builds (run from the exe's folder with game.toml)

Results: build\captures\perf\<label>\<game>\ (git-ignored).
#>
param(
    [ValidateSet('buu', 'log2', 'log', 'all')][string]$Game = 'all',
    [string]$Label = (Get-Date -Format 'yyyyMMdd-HHmmss'),
    [string]$Exe = 'build\Hyperbolic.exe',
    [switch]$Standalone,
    [string]$StandaloneDir,          # working folder of the standalone port (holds game.toml)
    [string]$Rom,                    # -Standalone: the ROM (the port's own roms\ path otherwise)
    [string]$Bios,                   # -Standalone: the BIOS (the port's own bios path otherwise)
    [int]$Repeats = 2,
    [switch]$Widescreen,             # switch the game's adaptive widescreen on for the runs
    [switch]$SaveBaseline,
    [switch]$NoBaseline
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$exePath = if ([IO.Path]::IsPathRooted($Exe)) { $Exe } else { Join-Path $root $Exe }
$exeDir = Split-Path $exePath
$env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
$games = if ($Game -eq 'all') { 'log', 'log2', 'buu' } else { @($Game) }
$worst = 0

foreach ($g in $games) {
    $out = Join-Path $root "build\captures\perf\$Label\$g"
    New-Item -ItemType Directory -Force $out | Out-Null
    $baseline = Join-Path $root "tools\perf\baseline_$g.json"
    $trace = Join-Path $out 'input_trace.txt'
    python -I (Join-Path $PSScriptRoot 'make_trace.py') --game $g $trace | Out-Null
    $frames = [int](python -I (Join-Path $PSScriptRoot 'make_trace.py') --game $g --print-frames)
    $segments = (python -I (Join-Path $PSScriptRoot 'make_trace.py') --game $g --print-segments)
    $work = if ($Standalone) { if ($StandaloneDir) { $StandaloneDir } else { $exeDir } } else { $exeDir }
    $cache = Join-Path $work 'recomp_cache'

    # -Widescreen: enable the game's adaptive view for these runs only.
    $modState = Join-Path $work 'mods\state.toml'
    $savedState = if (Test-Path $modState) { [IO.File]::ReadAllText($modState) } else { $null }
    if ($Widescreen) {
        $package = @{ buu = 'dragon-ball-z-buus-fury'; log2 = 'dragon-ball-z-legacy-of-goku-ii'; log = 'dragon-ball-z-legacy-of-goku' }[$g]
        New-Item -ItemType Directory -Force (Split-Path $modState) | Out-Null
        [IO.File]::WriteAllText($modState, "format_version = 1`n`n[[feature]]`npackage_id = `"$package.enhancement.adaptive-view`"`nid = `"adaptive-view`"`nenabled = true`n")
    }

    $csvs = @()
    try {
        $runs = @()
        foreach ($kind in 'cold', 'warm') { for ($i = 1; $i -le $Repeats; $i++) { $runs += "$kind$i" } }
        foreach ($run in $runs) {
            if ($run -like 'cold*') { Remove-Item $cache -Recurse -Force -ErrorAction SilentlyContinue }
            $save = Join-Path $out "$run.sav"; Remove-Item $save -ErrorAction SilentlyContinue
            $csv = Join-Path $out "$run.frames.csv"
            $env:GBARECOMP_FRAME_PHASE = $csv
            $env:GBARECOMP_PRESENT_CADENCE = '1'
            $env:GBARECOMP_PRESENT_CADENCE_DUMP = Join-Path $out "$run.present.csv"
            $env:GBARECOMP_INPUT_REPLAY = $trace
            $env:GBARECOMP_DIAGNOSTICS = '0'
            $common = @('--no-launcher', '--window', '--volume', '0', '--frames', $frames, '--save-path', "`"$save`"")
            $gameArgs = if ($Standalone) { $common + @('game.toml') } else { @('--play', $g) + $common }
            if ($Standalone -and $Rom) { $gameArgs += @('--rom', "`"$Rom`"") }
            if ($Standalone -and $Bios) { $gameArgs += @('--bios', "`"$Bios`"") }
            $sw = [Diagnostics.Stopwatch]::StartNew()
            $p = Start-Process -FilePath $exePath -WorkingDirectory $work -PassThru -ArgumentList $gameArgs `
                -RedirectStandardOutput (Join-Path $out "$run.log") -RedirectStandardError (Join-Path $out "$run.err.log")
            if (-not $p.WaitForExit(($frames / 50 + 90) * 1000)) { $p.Kill(); Write-Host "$g $run TIMEOUT" }
            Write-Host ("{0} {1}: exit={2} wall={3:n1}s csv={4}" -f $g, $run, $p.ExitCode, $sw.Elapsed.TotalSeconds, (Test-Path $csv))
            Remove-Item $save -ErrorAction SilentlyContinue
            if (Test-Path $csv) { $csvs += "$run.frames.csv" }
        }
    } finally {
        foreach ($v in 'GBARECOMP_FRAME_PHASE', 'GBARECOMP_PRESENT_CADENCE', 'GBARECOMP_PRESENT_CADENCE_DUMP',
                       'GBARECOMP_INPUT_REPLAY', 'GBARECOMP_DIAGNOSTICS') {
            Remove-Item "Env:$v" -ErrorAction SilentlyContinue
        }
        if ($Widescreen) {
            if ($null -eq $savedState) { Remove-Item $modState -ErrorAction SilentlyContinue }
            else { [IO.File]::WriteAllText($modState, $savedState) }
        }
    }

    if (-not $csvs) { Write-Host "${g}: no frame CSVs captured"; $worst = 2; continue }
    # Run the report from the results folder so runs are named cold1.frames.csv etc.
    $reportArgs = @('-I', (Join-Path $PSScriptRoot 'frametime_report.py')) + $csvs + @(
        '--segments', $segments, '--skip', '30', '--json', 'report.json', '--md', 'report.md')
    if ((Test-Path $baseline) -and -not $SaveBaseline -and -not $NoBaseline -and -not $Standalone) {
        $reportArgs += @('--baseline', $baseline)
    }
    Push-Location $out
    try { python @reportArgs | Out-Null; $code = $LASTEXITCODE } finally { Pop-Location }
    Write-Host ("{0}: report {1} (exit {2})" -f $g, (Join-Path $out 'report.md'), $code)
    if ($code -gt $worst) { $worst = $code }
    if ($SaveBaseline -and -not $Standalone) {
        Copy-Item (Join-Path $out 'report.json') $baseline -Force; Write-Host "baseline saved: $baseline"
    }
}
exit $worst
