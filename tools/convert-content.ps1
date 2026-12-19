<#
.SYNOPSIS
  Converts the game's content from your own copy of HuniePop: the title, the
  photo gallery, the locations and the sounds. Optional extras: Audrey's
  10th-anniversary photo (its two pictures, from the HuniePop wiki or your own
  copies) and the anniversary cover (its own gallery page; downloaded from
  HuniePot's link if it's still up).

.EXAMPLE
  ./tools/convert-content.ps1                      # into work/t2/content
  ./tools/convert-content.ps1 -Data "D:\Games\HuniePop\HuniePop_Data"
  ./tools/convert-content.ps1 -NoBonus             # without the bonus photo and cover
  ./tools/convert-content.ps1 -NoDownload          # don't download the cover (a copy in work/bonus is still used)
  ./tools/convert-content.ps1 -NoSounds            # keep the sound packs already converted (about 2 minutes)

.NOTES
  Audrey's bonus photo (HuniePop's 10th anniversary, art by Ninamo): its two
  pictures are downloaded from the HuniePop wiki into work/bonus/ (git-ignored)
  the first time, unless -NoDownload; copies you put there under the names
  below are used instead. Without both, the photo isn't added.
  The anniversary cover (art by Kopianget) is downloaded from the Google
  Drive link on HuniePot's website into work/bonus/ the first time (optional:
  a Drive link can disappear; if it fails, the content is converted without
  the cover page, and a copy you put there is used instead). Nothing from
  either goes in the repo.

  Encoded pages are kept in work/convert-cache, so converting again only
  encodes what changed.
#>
param(
    [string]$Data = 'C:\GOG Games\HuniePop\HuniePop_Data',
    [string]$Out = 'work/t2/content',
    [switch]$NoBonus,
    [switch]$NoDownload,
    [switch]$NoSounds
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$Convert = Join-Path $Root 'build\host\tools\nectar-convert\nectar-convert.exe'
if (-not (Test-Path $Convert)) { throw "Build the host tools first: ./tools/build.ps1 test" }

# Audrey's 10th-anniversary pictures (dry, wet): their names in work/bonus and
# the HuniePop wiki's copies.
$Bonus = @(
    @{ Name = 'Hp_10th_anniversary_audrey_dry.jpg'; Url = 'https://static.wikitide.net/huniepopwiki/a/a3/Hp_10th_anniversary_audrey_dry.jpg' },
    @{ Name = 'Hp_10th_anniversary_audrey_wet.jpg'; Url = 'https://static.wikitide.net/huniepopwiki/3/3f/Hp_10th_anniversary_audrey_wet.jpg' }
)
# The 10th-anniversary cover (art by Kopianget), a gallery page of its own:
# the Google Drive link on HuniePot's website (optional download).
$Cover = @{ Name = 'Hp_10th_anniversary_cover.jpg'; Url = 'https://drive.google.com/uc?export=download&id=1k5tjQ4H29FzZbNdStB6v9RpbJS4ywgzV' }
$BonusDir = Join-Path $Root 'work\bonus'

function Test-Jpeg([string]$Path) {
    if (-not (Test-Path $Path)) { return $false }
    $bytes = [IO.File]::ReadAllBytes($Path)
    return $bytes.Length -gt 10000 -and $bytes[0] -eq 0xFF -and $bytes[1] -eq 0xD8 -and $bytes[2] -eq 0xFF
}

$bonusArgs = @()
if (-not $NoBonus) {
    New-Item -ItemType Directory -Force $BonusDir | Out-Null
    $files = @()
    foreach ($b in $Bonus) {
        $path = Join-Path $BonusDir $b.Name
        if (-not (Test-Jpeg $path) -and -not $NoDownload) {
            # The HuniePop wiki's copies.
            Write-Host "Downloading $($b.Name) (the HuniePop wiki)..."
            try {
                Invoke-WebRequest -Uri $b.Url -OutFile "$path.part" -UserAgent 'Nectar-converter' -UseBasicParsing
                Move-Item -Force "$path.part" $path
            } catch {
                Write-Warning "Couldn't download $($b.Name): $($_.Exception.Message)"
                Remove-Item -Force "$path.part" -ErrorAction SilentlyContinue
            }
        }
        if (Test-Jpeg $path) { $files += ($path -replace '\\', '/') }
    }
    if ($files.Count -eq $Bonus.Count) {
        $bonusArgs = @('--bonus-photo', "audrey=$($files -join ',')")
    } else {
        Write-Host "Audrey's bonus photo: not added (to add it, put your copies of $(($Bonus | ForEach-Object { $_.Name }) -join ' and ') in $BonusDir)"
    }
    $coverPath = Join-Path $BonusDir $Cover.Name
    if (-not (Test-Jpeg $coverPath) -and -not $NoDownload) {
        Write-Host "Downloading $($Cover.Name) (optional: HuniePot's Google Drive link)..."
        try {
            Invoke-WebRequest -Uri $Cover.Url -OutFile "$coverPath.part" -UserAgent 'Nectar-converter' -UseBasicParsing
            Move-Item -Force "$coverPath.part" $coverPath
        } catch {
            Write-Warning "Couldn't download $($Cover.Name): $($_.Exception.Message)"
            Remove-Item -Force "$coverPath.part" -ErrorAction SilentlyContinue
        }
    }
    if (Test-Jpeg $coverPath) {
        $bonusArgs += @('--bonus-page', "10th Anniversary|audrey|$($coverPath -replace '\\', '/')")
    } else {
        Write-Host "The anniversary cover: not added (the download is off or failed; a copy named $($Cover.Name) in $BonusDir is used if you add one)"
    }
}

foreach ($scene in 'title', 'gallery', 'location') {
    $log = Join-Path (Split-Path -Parent $Out) "convert-$scene.log"
    $start = Get-Date
    $cmdArgs = @("convert-$scene", $Data, $Out)
    if ($scene -eq 'gallery' -or $scene -eq 'location') { $cmdArgs += $bonusArgs }
    & $Convert @cmdArgs > $log 2>&1
    if ($LASTEXITCODE -ne 0) { throw "convert-$scene failed: see $log" }
    $time = (Select-String -Path $log -Pattern '^time:' | Select-Object -First 1).Line
    Write-Host ("{0}: done in {1:N0} s ({2})" -f $scene, ((Get-Date) - $start).TotalSeconds, $time)
}
# The sounds: every clip as DSP-ADPCM, about 420 MB.
if (-not $NoSounds) {
    $log = Join-Path (Split-Path -Parent $Out) "convert-sounds.log"
    $start = Get-Date
    & $Convert convert-sounds $Data $Out > $log 2>&1
    if ($LASTEXITCODE -ne 0) { throw "convert-sounds failed: see $log" }
    $line = (Select-String -Path $log -Pattern '^sounds:' | Select-Object -Last 1).Line
    Write-Host ("sounds: done in {0:N0} s ({1})" -f ((Get-Date) - $start).TotalSeconds, $line)
}
if ($bonusArgs.Count -eq 0) { Remove-Item -Force (Join-Path $Out 'bonus.txt') -ErrorAction SilentlyContinue }
Write-Host "Content in $Out. Send it with ./tools/deploy-content.ps1 -Ftp -App"
