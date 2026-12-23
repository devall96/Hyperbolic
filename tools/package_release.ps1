<#
Build Hyperbolic's Windows release package from build\ (Release):

  powershell -NoProfile -ExecutionPolicy Bypass -File tools\package_release.ps1 -Version 0.1.0

Writes out\release\Hyperbolic-<version>-windows-x64.zip, SHA256SUMS.txt and BUILDINFO.json.

The package holds the program, its DLLs, Hyperbolic's own art and fonts, each game's recompiler config,
the preloaded mod manifests, the licences and the game kit (recompiler, module SDK and compiler) that
builds each game from the player's ROM on their PC (gbarecomp/docs/GAME_MODULES.md).

It never holds a ROM, a BIOS, any part of one, code recompiled from one, a picture or sound captured
from a game, a save, a save state, the player's settings, or a log. Files are copied in one by one from
a fixed list (never "everything in build\"), and the audit at the end (tools\audit_package.py) fails
the build if anything not on tools\package_allowlist.txt, any bytes of the three ROMs or the BIOS, any
recompiler-made name or any personal path is found. The audit also runs over the source tree.

-RomDir / -Bios point at the developer's own ROMs and BIOS, which the audit needs to look for their
bytes. Without them the package is still built but the script stops with an error unless -NoRomAudit
is given, because the strongest check did not run.
#>
param(
    [Parameter(Mandatory)][string]$Version,
    [string]$BuildDir = 'build',
    [string]$RomDir,                                           # holds "DBZ Buu", "DBZ LoG2", "DBZ LoG" (default: the folder above the repo)
    [string]$Bios,                                             # default: ..\Frog\gbarecomp\bios\gba_bios.bin
    [string]$ZigDir,                                           # the pristine trimmed Zig the kit was made from
    [switch]$NoRomAudit
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $RomDir) { $RomDir = Split-Path $root }
if (-not $Bios) { $Bios = Join-Path (Split-Path $root) 'Frog\gbarecomp\bios\gba_bios.bin' }
$build = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }
$name = "Hyperbolic-$Version-windows-x64"
$out = Join-Path $root 'out\release'
$stage = Join-Path $out $name

# The build must be a game-module build with the game kit: nothing linked in.
$cache = Get-Content (Join-Path $build 'CMakeCache.txt') -Raw
if ($cache -notmatch 'GBARECOMP_GAME_MODULE:BOOL=ON' -or -not (Test-Path (Join-Path $build 'gamekit\KIT_ID'))) {
    throw "$build is not a game-module build with the game kit; refusing to package it"
}
if (-not $ZigDir) {
    if ($cache -match 'HYPERBOLIC_ZIG_DIR:PATH=(.+)') { $ZigDir = $Matches[1].Trim() }
}
if (-not $ZigDir -or -not (Test-Path (Join-Path $ZigDir 'VERSION'))) { throw "cannot find the pristine Zig tree (-ZigDir)" }

if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
function Copy-One([string]$from, [string]$to) {
    $dest = Join-Path $stage $to
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item -LiteralPath $from -Destination $dest
}

# ---- the fixed list ----------------------------------------------------------
foreach ($f in 'Hyperbolic.exe', 'SDL2.dll', 'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll', 'gbarecomp-hqx.dll') {
    Copy-One (Join-Path $build $f) $f
}
# Fonts and Hyperbolic's own art, by name. Never assets\img\boxart_*: made from the player's ROMs.
foreach ($f in 'LatoLatin-Bold.ttf', 'LatoLatin-Regular.ttf', 'NotoSansSymbols2-Regular.ttf', 'OpenMoji-black-glyf.ttf',
               'ui_body.ttf', 'ui_bold.ttf', 'ui_title.ttf', 'licenses\Kanit-OFL.txt', 'licenses\Bangers-OFL.txt') {
    Copy-One (Join-Path $build "assets\fonts\$f") "assets\fonts\$f"
}
foreach ($f in 'brand_game.tga', 'verdict_bad.tga', 'verdict_none.tga', 'verdict_ok.tga',
               'verdict_warn.tga', 'flags.png', 'icon.png', 'icon.ico') {
    Copy-One (Join-Path $build "assets\img\$f") "assets\img\$f"
}
# The handheld on the Controls page is Hyperbolic's own drawing, taken from the source tree: never the
# launcher library's photograph of the console. Its logo mark (brand_mark.tga) is not shipped at all.
Copy-One (Join-Path $root 'art\pad\pad_gba.tga') 'assets\img\pad_gba.tga'
# Each game's config and licence, from the source tree (not from build\, where a run may have left files).
foreach ($g in 'buu', 'log', 'log2') {
    foreach ($f in Get-ChildItem (Join-Path $root "games\$g") -File) { Copy-One $f.FullName "games\$g\$($f.Name)" }
}
# Preloaded mod manifests, from the source tree (never the player's mods\state.toml).
foreach ($f in Get-ChildItem (Join-Path $root 'mods\preloaded\packages') -Recurse -File -Filter 'manifest.toml') {
    Copy-One $f.FullName ('mods\packages\' + $f.FullName.Substring((Join-Path $root 'mods\preloaded\packages').Length + 1))
}
# The game kit.
foreach ($f in 'KIT_ID', 'gba_bios.toml', 'gba_recompile.exe') { Copy-One (Join-Path $build "gamekit\$f") "gamekit\$f" }
foreach ($f in Get-ChildItem (Join-Path $build 'gamekit\sdk') -File) { Copy-One $f.FullName "gamekit\sdk\$($f.Name)" }
Copy-Item (Join-Path $build 'gamekit\zig') (Join-Path $stage 'gamekit\zig') -Recurse

# Folders for the player's files.
New-Item -ItemType Directory -Force (Join-Path $stage 'roms'), (Join-Path $stage 'bios') | Out-Null
Set-Content (Join-Path $stage 'roms\PUT YOUR ROMS HERE.txt') "Copy your own .gba files here (any file names), or drop them on the Hyperbolic window.`r`nSupported: the USA releases listed in README.txt." -Encoding ascii
Set-Content (Join-Path $stage 'bios\PUT YOUR BIOS HERE.txt') "Required: your own Game Boy Advance BIOS dump as gba_bios.bin, or drop it on the Hyperbolic window.`r`nSHA-1: 300c20df6731a33952ded8c436f7f186d25d3492" -Encoding ascii

# Licences.
Copy-One (Join-Path $root 'LICENSE') 'licenses\Hyperbolic-MIT.txt'
Copy-One (Join-Path $root 'THIRD_PARTY_NOTICES.md') 'THIRD_PARTY_NOTICES.md'
# RecompLauncher reads this from the top of the release (its docs: ADD-SUPPORT.md).
Copy-One (Join-Path $root 'recomplauncher.json') 'recomplauncher.json'
Copy-One (Join-Path $root 'gbarecomp\LICENSE') 'licenses\gbarecomp-PolyForm-Noncommercial-1.0.0.txt'
Copy-One (Join-Path $root 'gbarecomp\PERMISSIONS.md') 'licenses\gbarecomp-PERMISSIONS.md'
Copy-One (Join-Path $root 'gbarecomp\THIRD_PARTY_ATTRIBUTION.md') 'licenses\gbarecomp-THIRD-PARTY-ATTRIBUTION.md'
Copy-One (Join-Path $root 'recomp-ui\LICENSE') 'licenses\recomp-ui-MIT.txt'
# Graphics > Upscaling: the hqx library (LGPL-2.1+) is a separate, replaceable DLL, shipped with its
# complete source and build file (third-party\hqx, staged by gbarecomp_stage_hq2x).
foreach ($f in Get-ChildItem (Join-Path $build 'third-party\hqx') -File) { Copy-One $f.FullName "third-party\hqx\$($f.Name)" }
Copy-One 'C:\msys64\mingw64\share\licenses\SDL2\LICENSE.txt' 'licenses\SDL2-zlib.txt'
Copy-One 'C:\msys64\mingw64\share\licenses\gcc\COPYING.RUNTIME' 'licenses\GCC-Runtime-Library-Exception.txt'
Copy-One 'C:\msys64\mingw64\share\licenses\gcc\COPYING3' 'licenses\GPL-3.0.txt'
Copy-One 'C:\msys64\mingw64\share\licenses\libwinpthread\COPYING' 'licenses\winpthreads.txt'
Copy-One (Join-Path $root 'third_party\fonts\Kanit\OFL.txt') 'licenses\Kanit-OFL-1.1.txt'
Copy-One (Join-Path $root 'third_party\fonts\Bangers\OFL.txt') 'licenses\Bangers-OFL-1.1.txt'
Copy-One (Join-Path $root 'recomp-ui\assets\common\fonts\NOTICE.md') 'licenses\Launcher-fonts-NOTICE.md'
Copy-One (Join-Path $root 'recomp-ui\src\third_party\imgui\LICENSE.txt') 'licenses\DearImGui-MIT.txt'
Copy-One (Join-Path $root 'docs\README-release.txt') 'README.txt'

# A zip keeps local times without a time zone, and Zig 0.17.1 can lock itself up on files dated in the
# future (src/game_build.cpp, use_past_dates). Two days before the commit is in the past in every zone.
$date = [DateTimeOffset]::FromUnixTimeSeconds([long](git -C $root log -1 --format=%ct)).UtcDateTime.AddDays(-2)
foreach ($f in Get-ChildItem $stage -Recurse -File -Force) { $f.LastWriteTimeUtc = $date }

# ---- audit ---------------------------------------------------------------------
$roms = @()
foreach ($r in "DBZ Buu\Dragon Ball Z - Buu's Fury (USA).gba", 'DBZ LoG2\Dragon Ball Z - The Legacy of Goku II (USA).gba',
               'DBZ LoG\Dragon Ball Z - The Legacy of Goku (USA).gba') {
    $p = Join-Path $RomDir $r
    if (Test-Path -LiteralPath $p) { $roms += (Resolve-Path -LiteralPath $p).Path }
}
$haveAll = ($roms.Count -eq 3) -and (Test-Path -LiteralPath $Bios)
if (-not $haveAll -and -not $NoRomAudit) {
    throw "the three ROMs and the BIOS were not all found (-RomDir, -Bios): the audit cannot look for their bytes. Pass -NoRomAudit to package anyway."
}
# Personal strings: the Windows account name inside a user path, local folders, private contact details
# (the public GitHub handle is fine).
$needles = @('OneDrive\Documents', 'Claude Work', 'devall96@', "Users\$env:USERNAME", "Users/$env:USERNAME")
function Invoke-Audit([string[]]$extra) {
    # -P keeps the script's folder off the module path; not -I, because the audit needs numpy, which
    # is usually installed in the user's own packages.
    $a = @('-P', (Join-Path $root 'tools\audit_package.py')) + $extra
    foreach ($r in $roms) { $a += @('--rom', $r) }
    if (Test-Path -LiteralPath $Bios) { $a += @('--bios', (Resolve-Path -LiteralPath $Bios).Path) }
    python @a
    if ($LASTEXITCODE -ne 0) { throw 'release audit failed' }
}
$packageArgs = @($stage, '--allowlist', (Join-Path $root 'tools\package_allowlist.txt'), '--trusted', "$ZigDir=gamekit\zig")
foreach ($n in $needles) { $packageArgs += @('--needle', $n) }
Write-Host 'audit: the package'
Invoke-Audit $packageArgs
Write-Host 'audit: the source tree (files git tracks, submodules included)'
Invoke-Audit @($root, '--git', '--exceptions', (Join-Path $root 'tools\audit_source_exceptions.txt'))

# ---- zip, sums, build info ----------------------------------------------------
$zip = Join-Path $out "$name.zip"
Remove-Item -LiteralPath $zip -ErrorAction SilentlyContinue
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
$commit = { param($dir) (git -C $dir rev-parse HEAD).Trim() }
$info = [ordered]@{
    name = 'Hyperbolic'; version = $Version; platform = 'windows-x64'
    built_utc = (Get-Date).ToUniversalTime().ToString('o')
    hyperbolic_commit = & $commit $root
    gbarecomp_commit = & $commit (Join-Path $root 'gbarecomp')
    recomp_ui_commit = & $commit (Join-Path $root 'recomp-ui')
    rom_sha1 = [ordered]@{
        log = 'a3c8c76742f11fc6a3f6e3fcca20992458cac0b5'
        log2 = '18e0715dec419f3501c301511530d2edcd590f8b'
        buu = 'f1c4b07554d2a3b1ad2f325307051e775ce68087'
    }
    toolchain = 'MSYS2 MinGW-w64 GCC, CMake Release (-O3)'
    game_kit = (Get-Content (Join-Path $build 'gamekit\KIT_ID') -Raw).Trim()
    game_compiler = (Get-Content (Join-Path $build 'gamekit\zig\VERSION') -Raw).Trim()
    audited_against_roms = $haveAll
}
$info | ConvertTo-Json | Set-Content (Join-Path $out 'BUILDINFO.json') -Encoding utf8
$sums = foreach ($f in (Get-Item $zip), (Get-Item (Join-Path $out 'BUILDINFO.json'))) {
    '{0}  {1}' -f (Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower(), $f.Name
}
Set-Content (Join-Path $out 'SHA256SUMS.txt') $sums -Encoding ascii
Get-ChildItem $out -File | Select-Object Name, Length
