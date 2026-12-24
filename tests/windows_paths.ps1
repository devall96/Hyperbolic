# Runs the packaged Windows program from folders whose names have an umlaut,
# Polish letters, Japanese characters and a space, and checks that every file
# it reads or writes is in that folder.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\windows_paths.ps1 -Zip <zip> -Work <new folder>
#
# No game is involved: the "ROM" is a made-up file. The program takes it from
# the command line, remembers it, sets up the mods, reads its settings, and then
# refuses it because it isn't the game. No window opens, unless the file isn't
# found: then a file dialog can, and the program is ended after a minute. The
# names are put together from character codes, so this file stays plain ASCII.
#
# Last, the program in a plain folder with the ROM in such folders, remembered
# the way 0.1.1 wrote it down: an update must still find it.
#
# Needs Windows 10 version 1903 or newer: older Windows ignores the UTF-8 code
# page in the program's manifest.
param(
    [Parameter(Mandatory = $true)][string]$Zip,
    [Parameter(Mandatory = $true)][string]$Work
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Work) { throw "$Work exists already; name a new folder" }
$Work = (New-Item -ItemType Directory $Work).FullName
$out = "$Work-output"
New-Item -ItemType Directory $out | Out-Null

function Text([int[]]$codes) { -join ($codes | ForEach-Object { [char]$_ }) }
$names = [ordered]@{
    'space'    = 'My games'
    'umlaut'   = 'Spiele f' + (Text 0xFC) + 'r uns'
    'accent'   = 'Caf' + (Text 0xE9)
    # Letters western Windows turns into similar ones: without the UTF-8 code
    # page the program runs, but keeps its files in a second folder, "Laka".
    'polish'   = (Text 0x141, 0x105) + 'ka'
    'japanese' = (Text 0x30B2, 0x30FC, 0x30E0) + ' ' + (Text 0x65E5, 0x672C)
}

$script:failures = 0
function Check([string]$what, [bool]$ok, [string]$detail = '') {
    if ($ok) { Write-Host "  ok      $what"; return }
    $script:failures++
    Write-Host "  FAILED  $what  $detail"
}

# Starts the program, waits, and returns its exit code and everything it printed.
function Run([string]$exe, [string[]]$arguments, [hashtable]$environment, [int]$seconds) {
    foreach ($k in $environment.Keys) { [Environment]::SetEnvironmentVariable($k, $environment[$k], 'Process') }
    try {
        $quoted = $arguments | ForEach-Object { '"' + $_ + '"' }
        $p = Start-Process -FilePath $exe -ArgumentList $quoted -PassThru -NoNewWindow `
            -RedirectStandardOutput "$out\out.txt" -RedirectStandardError "$out\err.txt"
        $null = $p.Handle   # or ExitCode stays empty
        $code = 'no answer'
        if ($p.WaitForExit($seconds * 1000)) { $code = $p.ExitCode }
        else {
            & "$env:SystemRoot\System32\taskkill.exe" /PID $p.Id /T /F | Out-Null
            $null = $p.WaitForExit(10000)
        }
        $printed = (Get-Content "$out\out.txt", "$out\err.txt" -Encoding UTF8) -join "`n"
        return @{ Code = $code; Text = $printed }
    } finally {
        foreach ($k in $environment.Keys) { [Environment]::SetEnvironmentVariable($k, $null, 'Process') }
    }
}

# Virus scanners can hold a file for a moment after a program ends.
function Move-Program([string]$from, [string]$to) {
    for ($try = 1; ; $try++) {
        try { [IO.Directory]::Move($from, $to); return }
        catch { if ($try -ge 20) { throw }; Start-Sleep -Milliseconds 500 }
    }
}

# Back to a fresh installation.
function Clear-Player([string]$dir) {
    foreach ($old in 'native', 'logs', 'saves', 'config.ini', 'rom_log.cfg') {
        $path = Join-Path $dir $old
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    }
}

function Read-Utf8([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return '' }
    return [IO.File]::ReadAllText($path, [Text.Encoding]::UTF8).Trim()
}

$saved = @{}
foreach ($k in 'PATH', 'SDL_AUDIODRIVER', 'SDL_VIDEODRIVER') { $saved[$k] = [Environment]::GetEnvironmentVariable($k, 'Process') }
try {
    # Only the DLLs the zip ships, no sound, no window.
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:SDL_AUDIODRIVER = 'dummy'
    $env:SDL_VIDEODRIVER = 'dummy'

    Expand-Archive -LiteralPath $Zip -DestinationPath "$out\zip"
    $program = (Get-ChildItem -LiteralPath "$out\zip" -Directory | Select-Object -First 1).FullName

    Write-Host 'The programs'
    foreach ($file in 'Hyperbolic.exe', 'gamekit\gba_recompile.exe') {
        $bytes = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes("$program\$file"))
        Check "$file asks Windows for the UTF-8 code page" ($bytes -match '<activeCodePage[^>]*>UTF-8</activeCodePage>')
        Check "$file has one manifest" ([regex]::Matches($bytes, '<assembly ').Count -eq 1)
    }

    foreach ($kind in $names.Keys) {
        $name = $names[$kind]
        Write-Host "Folder with: $kind"
        $dir = Join-Path $Work $name
        Move-Program $program $dir
        $program = $dir
        $exe = Join-Path $dir 'Hyperbolic.exe'
        Clear-Player $dir
        $rom = Join-Path $Work "$name.gba"
        [IO.File]::WriteAllBytes($rom, (New-Object byte[] 1024))

        # Exit code 23: it opened the file and saw that it's none of the games.
        $r = Run $exe @('--game', $rom) @{} 60
        Check '--game opens the file' ($r.Code -eq 23) "exit code $($r.Code): $($r.Text)"

        # The start of a game, up to the point where the file is refused.
        $r = Run $exe @('--play', 'log', '--no-window', '--rom', $rom) @{} 60
        Check 'a game starts, up to the ROM check' `
            ($r.Code -eq 1 -and $r.Text -match 'ROM SHA-1 mismatch') "exit code $($r.Code): $($r.Text)"
        Check 'mods are available' ($r.Code -eq 1 -and $r.Text -notmatch 'mods unavailable') $r.Text
        Check 'the ROM is remembered in this folder' ((Read-Utf8 "$dir\rom_log.cfg") -eq $rom) (Read-Utf8 "$dir\rom_log.cfg")
        Check 'the save folder is in this folder' (Test-Path -LiteralPath "$dir\saves\log\states")

        # The same from the settings: the remembered ROM, config.ini, the log file.
        [IO.File]::WriteAllText("$dir\config.ini", "; test`r`n")
        $r = Run $exe @('--play', 'log') @{ GBARECOMP_NO_LAUNCHER = '1'; RECOMPLAUNCHER = '1' } 60
        $log = Read-Utf8 "$dir\logs\hyperbolic.log"
        Check 'the remembered ROM is found' ($r.Code -eq 1) "exit code $($r.Code): $($r.Text)"
        Check 'the log is in this folder' ($log -match 'ROM SHA-1 mismatch') $log
        Check 'config.ini is read from this folder' ($log -match 'load path=.*readable=1') $log

        # The game kit: the compiler and its cache.
        $r = Run $exe @('--kit-selftest') @{} 600
        Check 'the game kit builds and loads a module' ($r.Code -eq 0) "exit code $($r.Code): $($r.Text)"
        Check "the compiler's cache is in this folder" (Test-Path -LiteralPath "$dir\native\selftest\zig-cache")

        $found = @(Get-ChildItem -LiteralPath $Work -Directory | Where-Object { $_.Name -cne $name })
        Check 'no second folder appeared' ($found.Count -eq 0) (($found | ForEach-Object { $_.Name }) -join ', ')
        # Its own test folder: gone before the next name, so each name answers for itself.
        $found | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }
    }

    $dir = Join-Path $Work 'Hyperbolic'
    Move-Program $program $dir
    $exe = Join-Path $dir 'Hyperbolic.exe'
    foreach ($kind in $names.Keys) {
        Write-Host "Program in a plain folder, ROM in a folder with: $kind"
        Clear-Player $dir
        $folder = Join-Path "$out\roms" $names[$kind]
        [IO.Directory]::CreateDirectory($folder) | Out-Null
        $rom = Join-Path $folder 'game.gba'
        [IO.File]::WriteAllBytes($rom, (New-Object byte[] 1024))
        [IO.File]::WriteAllText("$dir\rom_log.cfg", "$rom`r`n")   # UTF-8, as 0.1.1 writes it
        $r = Run $exe @('--play', 'log') @{ GBARECOMP_NO_LAUNCHER = '1' } 60
        Check 'the remembered ROM is found' `
            ($r.Code -eq 1 -and $r.Text -match 'ROM SHA-1 mismatch') "exit code $($r.Code): $($r.Text)"
        Check 'it is still remembered' ((Read-Utf8 "$dir\rom_log.cfg") -eq $rom) (Read-Utf8 "$dir\rom_log.cfg")
    }
} finally {
    foreach ($k in $saved.Keys) { [Environment]::SetEnvironmentVariable($k, $saved[$k], 'Process') }
}
if ($script:failures) { Write-Host "$($script:failures) checks failed"; exit 1 }
Write-Host 'All checks passed'
exit 0
