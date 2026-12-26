<#
.SYNOPSIS
  Copies converted content and the layouts to the 3DS's SD card (or Azahar's),
  or sends them over Wi-Fi to the ftpd app on the console.

.EXAMPLE
  ./tools/deploy-content.ps1                 # to Azahar's emulated SD card
  ./tools/deploy-content.ps1 -Sd E:\         # to an SD card in a reader
  ./tools/deploy-content.ps1 -Content work/t2/content
  ./tools/deploy-content.ps1 -Ftp            # over Wi-Fi to ftpd (console address as for build.ps1 link)
  ./tools/deploy-content.ps1 -Ftp -App       # ...and the release build's nectar.3dsx
  ./tools/deploy-content.ps1 -Ftp -Ip 192.168.1.20 -Port 5000

.NOTES
  Content comes from tools/convert-content.ps1 (the default folder is
  work/t2/content, where that script writes). On the SD card it goes to
  3ds/nectar/content and 3ds/nectar/layouts, replacing what is there, so
  files from older conversions don't linger. Your own game copy only:
  content is never shared or committed.

  Over FTP (tools/ftp-deploy.py): start ftpd on the console (it shows its
  address and port, 5000 by default). Only files that changed since the
  last upload to that console are sent (work/ftp-state/<address>.json
  remembers what went up), and files an older conversion left there are
  deleted. -Clean empties the console's content folder first and removes
  its subfolders, for a full upload (use it once if the SD card got content
  some other way). The address: -Ip, then $env:NECTAR_3DS_IP, then the
  first line of work/console-ip.txt (not committed), as build.ps1 link.
  -App also sends the 3DS build (release; -DebugApp for debug) as
  3ds/nectar/nectar.3dsx. -NoContent leaves the converted content out (the
  SD card keeps its own, e.g. Azahar's from Setup): only the layouts, and
  the app with -App. -Cia (over FTP, with -App or -DebugApp) also builds
  that build as Nectar.cia (tools/make-cia.ps1) and sends it to the SD
  card's cias folder, for FBI to install.
#>
param(
    [string]$Sd,
    [string]$Content = 'work/t2/content',
    # Folder name on the SD card: content (what the game loads), or e.g.
    # content-crisp to compare converter settings on the console.
    [string]$As = 'content',
    [switch]$Ftp,
    [string]$Ip,
    [int]$Port = 5000,
    [switch]$App,
    [switch]$DebugApp,
    [switch]$Clean,
    [switch]$NoContent,
    [switch]$Cia
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
# The console's address, kept outside the repo (as in build.ps1).
$ipFile = Join-Path $Root 'work\console-ip.txt'
$DefaultConsoleIp = if (Test-Path $ipFile) { (Get-Content $ipFile -TotalCount 1).Trim() } else { '' }

$source = if ([IO.Path]::IsPathRooted($Content)) { $Content } else { Join-Path $Root $Content }
if (-not $NoContent -and -not (Test-Path (Join-Path $source 'manifest.bin'))) {
    throw "No converted content in $source (run tools/convert-content.ps1 first)"
}

if ($Ftp) {
    $address = if ($Ip) { $Ip } elseif ($env:NECTAR_3DS_IP) { $env:NECTAR_3DS_IP } else { $DefaultConsoleIp }
    if (-not $address) { throw 'No console address: pass -Ip (ftpd shows it at the top), set $env:NECTAR_3DS_IP, or put it in work\console-ip.txt' }
    $python = (Get-Command python -ErrorAction SilentlyContinue).Source
    if (-not $python) { throw 'Python is needed for -Ftp (tools/ftp-deploy.py)' }
    $ftpArgs = @(
        '-I', (Join-Path $Root 'tools\ftp-deploy.py'), $address, '--port', $Port,
        '--state', (Join-Path $Root "work\ftp-state\$address.json"),
        '--dir', "$(Join-Path $Root 'layouts')=3ds/nectar/layouts",
        '--mkdir', '3ds/nectar/saves'  # your PC save goes here (HuniePopSaveData1.game)
    )
    if (-not $NoContent) {
        $ftpArgs += @('--dir', "$source=3ds/nectar/$As")
        if ($Clean) { $ftpArgs += @('--clean', "3ds/nectar/$As") }
    }
    if ($App -or $DebugApp) {
        $preset = if ($DebugApp) { '3ds-debug' } else { '3ds-release' }
        $appFile = Join-Path $Root "build\$preset\app\nectar.3dsx"
        if (-not (Test-Path $appFile)) { throw "No $appFile (run ./tools/build.ps1 3ds$(if (-not $DebugApp) { ' -Release' }) first)" }
        $ftpArgs += @('--file', "$appFile=3ds/nectar/nectar.3dsx")
        if ($Cia) {
            # The same build as a CIA, for FBI to install (copying it there
            # doesn't install it).
            $ciaFile = Join-Path $Root "build\$preset\app\Nectar.cia"
            & (Join-Path $PSScriptRoot 'make-cia.ps1') (Join-Path $Root "build\$preset\app\nectar.elf") $ciaFile
            $ftpArgs += @('--file', "$ciaFile=cias/Nectar.cia")
        }
    }
    & $python @ftpArgs
    if ($LASTEXITCODE -ne 0) { throw "FTP upload failed (exit $LASTEXITCODE)" }
    return
}

if (-not $Sd) { $Sd = Join-Path $env:APPDATA 'Azahar\sdmc' }
$target = Join-Path $Sd '3ds\nectar'
foreach ($dir in $(if ($NoContent) { @('layouts') } else { @($As, 'layouts') })) {
    $dest = Join-Path $target $dir
    if (Test-Path $dest) { Get-ChildItem $dest -Recurse -File | ForEach-Object { $_.Delete() } }
    New-Item -ItemType Directory -Force $dest | Out-Null
}
if (-not $NoContent) { Copy-Item -Recurse -Force (Join-Path $source '*') (Join-Path $target $As) }
Copy-Item -Force (Join-Path $Root 'layouts\*.txt') (Join-Path $target 'layouts')
# The gallery photos' depth files.
New-Item -ItemType Directory -Force (Join-Path $target 'layouts\depth') | Out-Null
Copy-Item -Force (Join-Path $Root 'layouts\depth\*.txt') (Join-Path $target 'layouts\depth')
# The girls' depth files, each girl as one picture.
New-Item -ItemType Directory -Force (Join-Path $target 'layouts\girl-depth') | Out-Null
Copy-Item -Force (Join-Path $Root 'layouts\girl-depth\*.txt') (Join-Path $target 'layouts\girl-depth')
New-Item -ItemType Directory -Force (Join-Path $target 'saves') | Out-Null     # your PC save goes here (HuniePopSaveData1.game)
if ($App -or $DebugApp) {
    $preset = if ($DebugApp) { '3ds-debug' } else { '3ds-release' }
    Copy-Item -Force (Join-Path $Root "build\$preset\app\nectar.3dsx") (Join-Path $target 'nectar.3dsx')
}

$bytes = (Get-ChildItem $target -Recurse -File | Measure-Object Length -Sum).Sum
Write-Host ("Deployed to {0}: {1:N1} MB" -f $target, ($bytes / 1MB))
