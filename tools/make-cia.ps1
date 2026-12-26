<#
.SYNOPSIS
  Builds Nectar.cia (the app for the HOME Menu, unique ID 0xEC7A2) from a 3DS
  build's nectar.elf: the icon, the banner art and a chime, then makerom.

.EXAMPLE
  ./tools/make-cia.ps1 build/3ds-release/app/nectar.elf build/3ds-release/app/Nectar.cia

.NOTES
  Used by make-release.ps1 (the ship build) and deploy-content.ps1 -Cia.
  Tools (found where they are, or set the variable): bannertool
  (NECTAR_BANNERTOOL), makerom (NECTAR_MAKEROM), Python with Pillow. The
  banner and icon parts are made in -Work (default: a folder beside -Out).
#>
param(
    [Parameter(Mandatory, Position = 0)][string]$Elf,
    [Parameter(Mandatory, Position = 1)][string]$Out,
    [string]$Work
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
if (-not $Work) { $Work = Join-Path (Split-Path -Parent $Out) 'cia-parts' }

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

if (-not (Test-Path $Elf)) { throw "No $Elf (build the 3DS app first)" }
New-Item -ItemType Directory -Force $Work | Out-Null
New-Item -ItemType Directory -Force (Split-Path -Parent $Out) | Out-Null

# NECTAR_BANNERTOOL and NECTAR_MAKEROM name the two .exe files, or they're found on PATH.
$bannertool = Find-Tool 'NECTAR_BANNERTOOL' @((Get-Command bannertool -ErrorAction SilentlyContinue).Source)
$makerom = Find-Tool 'NECTAR_MAKEROM' @((Get-Command makerom -ErrorAction SilentlyContinue).Source, 'C:\devkitPro\tools\bin\makerom.exe')
Invoke-Checked 'python' @((Join-Path $PSScriptRoot 'release\make-banner.py'), (Join-Path $Root 'art\banner 1.png'), $Work)
Invoke-Checked $bannertool @('makebanner', '-i', (Join-Path $Work 'banner.png'), '-a', (Join-Path $Work 'banner.wav'),
    '-o', (Join-Path $Work 'banner.bnr'))
Invoke-Checked $bannertool @('makesmdh', '-s', 'Nectar', '-l', 'HuniePop on the 3DS', '-p', 'Nectar',
    '-i', (Join-Path $Root 'app\icon.png'), '-o', (Join-Path $Work 'icon.icn'))
Invoke-Checked $makerom @('-f', 'cia', '-o', $Out, '-elf', $Elf,
    '-rsf', (Join-Path $Root 'app\nectar-cia.rsf'), '-icon', (Join-Path $Work 'icon.icn'),
    '-banner', (Join-Path $Work 'banner.bnr'), '-target', 't', '-exefslogo')
