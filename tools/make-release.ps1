<#
.SYNOPSIS
  Builds the players' release: x_release/Nectar-Windows.zip, and with
  -Desktop Nectar-Linux.tar.gz and Nectar-Mac.zip too.

.EXAMPLE
  ./tools/make-release.ps1             # build the converter, the ship 3DS build and the CIA, then zip
  ./tools/make-release.ps1 -SkipBuild  # zip from the last builds
  ./tools/make-release.ps1 -Desktop x_release/desktop
      # also Linux and Mac: x_release/desktop holds the two downloads from a
      # run of the "Linux and Mac programs" workflow on GitHub
      # (.github/workflows/desktop.yml), nectar-linux and nectar-mac, as
      # GitHub gives them (.zip)

.NOTES
  Nectar-Windows.zip holds one folder, Nectar:
    Nectar Setup.exe     double-click: the setup window (tools/setup, .NET 10 Windows
                         Forms, self-contained in one file)
    Nectar.cia           the app for the HOME Menu (unique ID 0xEC7A2), beside the 3dsx
    README.txt           tools/release/README.txt (Windows' parts: pack.py)
    THIRD-PARTY.txt      tools/release/THIRD-PARTY.txt (likewise)
    version.txt
    setup\               nectar-convert.exe (Release) and MinGW's 3 runtime DLLs,
                         links.txt (the downloads' addresses), the converter's
                         data, the layouts, Nectar's art
    3ds\nectar\          copied to the SD card: nectar.3dsx and the layouts;
                         the setup adds content (and saves)
  Nothing from the game or the extras is in it: the setup downloads the
  extras and converts the player's own copy.
  Nectar-Linux.tar.gz and Nectar-Mac.zip: the same files with the Linux or
  Mac programs (Nectar Setup, the converter, innoextract) in place of
  Windows' (tools/release/pack.py; the Mac's inside Nectar Setup.app, which
  rcodesign then seals: NECTAR_RCODESIGN or rcodesign on PATH, from
  https://github.com/indygreg/apple-platform-rs/releases).
  Beside it, nectar-src.zip: the same commit's source (git archive), only
  what building the converter, the 3dsx and the CIA needs, in a folder
  nectar-src with the same version.txt.
  Tools (found where they are, or set the variable): bannertool
  (NECTAR_BANNERTOOL), makerom (NECTAR_MAKEROM), Python with Pillow, the
  .NET 10 SDK (dotnet).
#>
param(
    [switch]$SkipBuild,
    [string]$Desktop
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Src = Join-Path $PSScriptRoot 'release'
$ConvertExe = Join-Path $Root 'build\host-release\tools\nectar-convert\nectar-convert.exe'
$ShipDir = Join-Path $Root 'build\3ds-ship\app'
$App = Join-Path $ShipDir 'nectar.3dsx' # the players' build (no debug hooks or way back to the title)
$Elf = Join-Path $ShipDir 'nectar.elf'
$Work = Join-Path $Root 'build\release'
$Stage = Join-Path $Work 'Nectar'
$ZipPath = Join-Path $Root 'x_release\Nectar-Windows.zip'
$SetupExe = Join-Path $Root 'build\setup-publish\Nectar Setup.exe'

function Find-Tool([string]$EnvName, [string[]]$Candidates) {
    $fromEnv = [Environment]::GetEnvironmentVariable($EnvName)
    if ($fromEnv) { return $fromEnv }
    foreach ($c in $Candidates) { if ($c -and (Test-Path $c)) { return $c } }
    throw "Couldn't find a tool for $EnvName. Set `$env:$EnvName to its full path."
}
function Invoke-Checked([string]$Exe, [string[]]$ArgList) {
    & $Exe @ArgList | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Failed ($LASTEXITCODE): $Exe $($ArgList -join ' ')" }
}

if (-not $SkipBuild) {
    # The converter: optimized (the Debug host build is slow at converting).
    # Its MinGW runtime DLLs ship beside it (a fully static link fails with
    # CLion's MinGW: winpthread / msvcrt symbols).
    $clion = Join-Path $env:LOCALAPPDATA 'Programs\CLion\bin'
    $cmake = Find-Tool 'NECTAR_HOST_CMAKE' @("$clion\cmake\win\x64\bin\cmake.exe", 'C:\Program Files\CMake\bin\cmake.exe')
    $cxx = Find-Tool 'NECTAR_HOST_CXX' @("$clion\mingw\bin\g++.exe")
    $ninja = Find-Tool 'NECTAR_HOST_NINJA' @("$clion\ninja\win\x64\ninja.exe")
    $env:PATH = (Split-Path $cxx) + ';' + $env:PATH
    Invoke-Checked $cmake @('-S', $Root, '-B', (Join-Path $Root 'build\host-release'), '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', '-DNECTAR_PLATFORM=headless', '-DNECTAR_BUILD_TESTS=OFF',
        "-DCMAKE_CXX_COMPILER=$($cxx -replace '\\','/')",
        "-DCMAKE_C_COMPILER=$((Join-Path (Split-Path $cxx) 'gcc.exe') -replace '\\','/')",
        "-DCMAKE_MAKE_PROGRAM=$($ninja -replace '\\','/')")
    Invoke-Checked $cmake @('--build', (Join-Path $Root 'build\host-release'), '--target', 'nectar-convert')
    & (Join-Path $PSScriptRoot 'build.ps1') 3ds -Ship
    # The setup window: one exe with .NET inside (no .NET to install).
    # Compressed; nothing unpacked to a temp folder.
    Invoke-Checked 'dotnet' @('publish', (Join-Path $Root 'tools\setup\NectarSetup.csproj'), '-c', 'Release', '-r', 'win-x64',
        '--self-contained', 'true', '-p:PublishSingleFile=true', '-p:EnableCompressionInSingleFile=true',
        '-o', (Join-Path $Root 'build\setup-publish'), '-nologo')
}
foreach ($f in @($ConvertExe, $App, $Elf, $SetupExe)) { if (-not (Test-Path $f)) { throw "Missing $f (run without -SkipBuild)" } }

if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
New-Item -ItemType Directory -Force $Stage | Out-Null

# ---- The CIA: the icon, the banner art and a chime, makerom (tools/make-cia.ps1) ----
& (Join-Path $PSScriptRoot 'make-cia.ps1') $Elf (Join-Path $Stage 'Nectar.cia') -Work $Work

# ---- The folder -------------------------------------------------------------------------
# Text files with Windows line endings (Notepad).
function Copy-Text([string]$From, [string]$To) {
    $text = [IO.File]::ReadAllText($From) -replace "`r?`n", "`r`n"
    [IO.File]::WriteAllText($To, $text, (New-Object Text.UTF8Encoding $false))
}
$setup = Join-Path $Stage 'setup'
$nectar = Join-Path $Stage '3ds\nectar'
foreach ($d in @($setup, (Join-Path $setup 'converter\data'), (Join-Path $setup 'layouts'), (Join-Path $setup 'art'),
                 $nectar, (Join-Path $nectar 'layouts'))) {
    New-Item -ItemType Directory -Force $d | Out-Null
}
Copy-Item -Force $SetupExe $Stage
foreach ($n in @('README.txt', 'THIRD-PARTY.txt')) {
    Invoke-Checked 'python' @('-I', (Join-Path $Src 'pack.py'), 'text', (Join-Path $Src $n), 'windows', (Join-Path $Stage $n))
}
Copy-Text (Join-Path $Src 'links.txt') (Join-Path $setup 'links.txt')
Copy-Item -Force $ConvertExe $setup
foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    Copy-Item -Force (Join-Path (Split-Path $ConvertExe) $dll) $setup
}
Copy-Item -Force (Join-Path $Root 'converter\data\*.txt') (Join-Path $setup 'converter\data')
# Nectar's own art the layouts name (file=): the tap hint's stylus, and its credits.
foreach ($f in @('stylus-2x.png', 'stylus-2x-shadow.png', 'CREDITS.md')) { Copy-Item -Force (Join-Path $Root "art\$f") (Join-Path $setup 'art') }
Copy-Item -Force (Join-Path $Root 'layouts\*.txt') (Join-Path $setup 'layouts')
Copy-Item -Force (Join-Path $Root 'layouts\*.txt') (Join-Path $nectar 'layouts')
# The gallery photos' depth: the console's, with its layouts.
New-Item -ItemType Directory -Force (Join-Path $nectar 'layouts\depth') | Out-Null
Copy-Item -Force (Join-Path $Root 'layouts\depth\*.txt') (Join-Path $nectar 'layouts\depth')
# The girls' depth, each as one picture.
New-Item -ItemType Directory -Force (Join-Path $nectar 'layouts\girl-depth') | Out-Null
Copy-Item -Force (Join-Path $Root 'layouts\girl-depth\*.txt') (Join-Path $nectar 'layouts\girl-depth')
Copy-Item -Force $App $nectar
# The saves folder: there from the start, with a note (a zip keeps no empty
# folder). The game makes it too if it's missing.
New-Item -ItemType Directory -Force (Join-Path $nectar 'saves') | Out-Null
[IO.File]::WriteAllText((Join-Path $nectar 'saves\README.txt'), ("Nectar's saves (HuniePopSaveData1.game, the PC game's format).`r`n" +
    "The setup can copy your PC save here; with none, Nectar makes a new one.`r`n"), (New-Object Text.UTF8Encoding $false))

# Git for Windows when it's there: devkitPro's MSYS2 git (first on PowerShell's
# path) lists a bogus untracked "C:/" and stamps a clean tree dirty.
$git = 'git'
foreach ($g in @('C:\Program Files\Git\cmd\git.exe', 'C:\Program Files (x86)\Git\cmd\git.exe')) { if (Test-Path $g) { $git = $g; break } }
# A git checkout: the combined Nectar repo (this folder is its hp1/, the code
# both games share in ../shared) or GitHub's copy (all in this folder).
$isRepo = (& $git -C $Root rev-parse --is-inside-work-tree 2>$null) -eq 'true'
$Shared = Join-Path (Split-Path -Parent $Root) 'shared'
$hasShared = $isRepo -and (Test-Path (Join-Path $Shared 'platform\CMakeLists.txt'))
if ($isRepo) {
    $commit = (& $git -C $Root rev-parse --short HEAD).Trim()
    # Uncommitted changes in what this build is made of (not hp2's).
    $mine = @('--', '.') + $(if ($hasShared) { @('../shared') } else { @() })
    $dirty = if (& $git -C $Root status --porcelain @mine) { ' (with uncommitted changes)' } else { '' }
} else {
    # Built from nectar-src.zip: its version.txt names the commit.
    $from = Join-Path $Root 'version.txt'
    $commit = if ((Test-Path $from) -and ((Get-Content -Raw $from) -match 'commit (\w+)')) { $Matches[1] } else { 'unknown' }
    $dirty = ' (built from nectar-src.zip)'
}
Set-Content -Path (Join-Path $Stage 'version.txt') -Value "Nectar $(Get-Date -Format yyyy-MM-dd), commit $commit$dirty" -Encoding ASCII

New-Item -ItemType Directory -Force (Split-Path $ZipPath) | Out-Null
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
Compress-Archive -Path $Stage -DestinationPath $ZipPath
Write-Host ("Release: {0} ({1:N1} MB, commit {2}{3})" -f $ZipPath, ((Get-Item $ZipPath).Length / 1MB), $commit, $dirty)

# ---- Linux and Mac: the same files with their own programs ----------------------------------
if ($Desktop) {
    function Find-Download([string]$Name) {
        $from = @(Get-ChildItem -Path $Desktop -File | Where-Object { $_.Name -like "$Name*" } | Sort-Object LastWriteTime)
        if ($from.Count -eq 0) { throw "No $Name download in $Desktop (from the workflow's run on GitHub)." }
        return $from[-1].FullName
    }
    $pack = Join-Path $Src 'pack.py'
    $out = Split-Path $ZipPath
    Invoke-Checked 'python' @('-I', $pack, 'linux', $Stage, (Find-Download 'nectar-linux'), (Join-Path $out 'Nectar-Linux.tar.gz'))
    # The Mac app laid out with the 3DS files inside, sealed (ad hoc: no
    # Apple account), then zipped.
    $rcodesign = Find-Tool 'NECTAR_RCODESIGN' @((Get-Command rcodesign -ErrorAction SilentlyContinue).Source)
    $mac = Join-Path $Work 'mac'
    Invoke-Checked 'python' @('-I', $pack, 'mac', $Stage, (Find-Download 'nectar-mac'), $mac)
    Invoke-Checked $rcodesign @('sign', (Join-Path $mac 'Nectar\Nectar Setup.app'))
    Invoke-Checked 'python' @('-I', $pack, 'mac-zip', $mac, (Join-Path $out 'Nectar-Mac.zip'))
}

# ---- The source beside it: x_release/nectar-src.zip ---------------------------------------
# What compiling the converter, the 3dsx and the CIA needs, and nothing else
# (no documents, plans or dev tools): the CMake project, its code and tests,
# the vendored libraries (their READMEs carry their licences), the layouts
# and the converter's data, build.ps1 and this script with tools/release, and
# the art the builds use. The same commit's tree (git archive: only what's
# committed), in one folder, nectar-src, with the same version.txt; the zip's
# comment is the commit's id. Outside it: devkitPro, a host compiler, CMake,
# bannertool and makerom, Python with Pillow.
if ($isRepo) {
    $SrcZip = Join-Path $Root 'x_release\nectar-src.zip'
    if (Test-Path $SrcZip) { Remove-Item -Force $SrcZip }
    $srcPaths = @('README.md', 'LICENSE', 'THIRD-PARTY.md', 'CMakeLists.txt', 'CMakePresets.json', '.gitattributes',
        'app', 'core', 'formats', 'platform', 'save', 'converter', 'tests', 'third_party', 'layouts',
        'tools/build.ps1', 'tools/make-release.ps1', 'tools/make-cia.ps1', 'tools/release', 'tools/setup',
        'tools/nectar-convert', 'tools/nectar-preview', 'tools/nectar-save', 'tools/ease-dump',
        'art/banner 1.png', 'art/icon.png', 'art/stylus-2x.png', 'art/stylus-2x-shadow.png', 'art/CREDITS.md')
    if ($hasShared) {
        # The shared code goes beside the rest, as in GitHub's copy.
        $srcPaths = @($srcPaths | Where-Object { $_ -notin @('platform', 'third_party') })
    }
    Invoke-Checked $git (@('-C', $Root, 'archive', '--format=zip', '--prefix=nectar-src/',
        "--add-file=$(Join-Path $Stage 'version.txt')", '-o', $SrcZip, 'HEAD', '--') + $srcPaths)
    if ($hasShared) {
        # From the repo's top and its whole tree (a subtree, HEAD:shared, would
        # lose the repo's line-ending rules); shared/ dropped from the names.
        $sharedZip = Join-Path $Work 'nectar-src-shared.zip'
        Invoke-Checked $git @('-C', (Split-Path -Parent $Root), 'archive', '--format=zip', '-o', $sharedZip,
            'HEAD', '--', 'shared/platform', 'shared/third_party')
        Invoke-Checked 'python' @('-I', '-c', 'import sys, zipfile; d = zipfile.ZipFile(sys.argv[1], "a"); s = zipfile.ZipFile(sys.argv[2]); [d.writestr(i.filename.replace("shared/", "nectar-src/", 1), s.read(i), zipfile.ZIP_DEFLATED) for i in s.infolist() if not i.is_dir()]; d.close()', $SrcZip, $sharedZip)
    }
    Write-Host ("Source: {0} ({1:N1} MB, commit {2})" -f $SrcZip, ((Get-Item $SrcZip).Length / 1MB), $commit)
}
