<#
.SYNOPSIS
  One-command builds for Nectar.

.EXAMPLE
  ./tools/build.ps1 test           # host build + unit tests + headless smoke test
  ./tools/build.ps1 3ds            # 3DS debug build -> build/3ds-debug/app/nectar.3dsx
  ./tools/build.ps1 3ds -Release   # 3DS release build
  ./tools/build.ps1 3ds -Ship      # the players' build (release's code today; the cheats stay behind the code)
  ./tools/build.ps1 run            # 3DS build, then open in Azahar
  ./tools/build.ps1 link           # 3DS build, then send to the console with 3dslink

.NOTES
  The devkitPro CMake toolchain only runs from devkitPro's msys2 shell, so
  3DS builds go through its bash. Host builds use CLion's bundled
  CMake/Ninja/MinGW unless overridden with environment variables:
    NECTAR_HOST_CMAKE, NECTAR_HOST_CXX, NECTAR_HOST_NINJA,
    NECTAR_DKP_BASH, NECTAR_AZAHAR, NECTAR_3DSLINK,
    NECTAR_3DS_IP (console address for 3dslink)

  `link` sends to the console's address: -Ip, else $env:NECTAR_3DS_IP,
  else the first line of work/console-ip.txt (not committed). With none of
  them (or -Ip broadcast), 3dslink searches the network; that search can
  leave by WSL's virtual adapter and never reach the console.
#>
param(
    [Parameter(Position = 0)]
    [ValidateSet('3ds', 'test', 'run', 'link')]
    [string]$Target = 'test',
    [switch]$Release,
    [switch]$Ship,
    [string]$Ip
)

# The console's address on your network, kept outside the repo (e.g. 192.168.1.20).
$ipFile = Join-Path (Split-Path -Parent $PSScriptRoot) 'work\console-ip.txt'
$DefaultConsoleIp = if (Test-Path $ipFile) { (Get-Content $ipFile -TotalCount 1).Trim() } else { '' }

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot

function Find-Tool([string]$EnvName, [string[]]$Candidates) {
    $fromEnv = [Environment]::GetEnvironmentVariable($EnvName)
    if ($fromEnv) { return $fromEnv }
    foreach ($c in $Candidates) { if (Test-Path $c) { return $c } }
    throw "Couldn't find a tool for $EnvName. Set `$env:$EnvName to its full path."
}

function Invoke-Checked([string]$Exe, [string[]]$ArgList) {
    & $Exe @ArgList | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Failed ($LASTEXITCODE): $Exe $($ArgList -join ' ')" }
}

function Build-3ds {
    $preset = if ($Ship) { '3ds-ship' } elseif ($Release) { '3ds-release' } else { '3ds-debug' }
    $bash = Find-Tool 'NECTAR_DKP_BASH' @('C:\devkitPro\msys2\usr\bin\bash.exe')
    # D:\Development\... -> /d/Development/... for the msys2 shell
    $unixRoot = '/' + $Root.Substring(0, 1).ToLower() + ($Root.Substring(2) -replace '\\', '/')
    $cmd = "export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM; " +
           "cd '$unixRoot' && cmake --preset $preset && cmake --build --preset $preset"
    Invoke-Checked $bash @('-lc', $cmd)
    $out = Join-Path $Root "build\$preset\app\nectar.3dsx"
    if (-not (Test-Path $out)) { throw "Build finished but $out is missing" }
    Write-Host "Built $out"
    return $out
}

function Build-Host {
    $clion = Join-Path $env:LOCALAPPDATA 'Programs\CLion\bin'
    # CLion's bundled cmake, or a CMake of its own (a CLion update can drop the bundled one).
    $cmake = Find-Tool 'NECTAR_HOST_CMAKE' @("$clion\cmake\win\x64\bin\cmake.exe", 'C:\Program Files\CMake\bin\cmake.exe')
    $ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
    $cxx = Find-Tool 'NECTAR_HOST_CXX' @("$clion\mingw\bin\g++.exe")
    $ninja = Find-Tool 'NECTAR_HOST_NINJA' @("$clion\ninja\win\x64\ninja.exe")
    # MinGW's runtime DLLs must be on PATH for the test executables.
    $env:PATH = (Split-Path $cxx) + ';' + $env:PATH
    Push-Location $Root
    try {
        Invoke-Checked $cmake @('--preset', 'host',
            "-DCMAKE_CXX_COMPILER=$($cxx -replace '\\','/')",
            "-DCMAKE_C_COMPILER=$((Join-Path (Split-Path $cxx) 'gcc.exe') -replace '\\','/')",
            "-DCMAKE_MAKE_PROGRAM=$($ninja -replace '\\','/')")
        Invoke-Checked $cmake @('--build', '--preset', 'host')
        Invoke-Checked $ctest @('--preset', 'host')
    } finally {
        Pop-Location
    }
}

switch ($Target) {
    '3ds' { Build-3ds | Out-Null }
    'test' { Build-Host }
    'run' {
        $file = Build-3ds
        $azahar = Find-Tool 'NECTAR_AZAHAR' @('C:\azahar\azahar.exe')
        Start-Process $azahar -ArgumentList "`"$file`""
    }
    'link' {
        $file = Build-3ds
        $link = Find-Tool 'NECTAR_3DSLINK' @('C:\devkitPro\tools\bin\3dslink.exe')
        $address = if ($Ip) { $Ip } elseif ($env:NECTAR_3DS_IP) { $env:NECTAR_3DS_IP } elseif ($DefaultConsoleIp) { $DefaultConsoleIp } else { 'broadcast' }
        Write-Host 'On the console: Homebrew Launcher, press Y (NetLoader). Log output follows.'
        if ($address -eq 'broadcast') {
            Invoke-Checked $link @('-s', $file)
        } else {
            Write-Host "Sending to $address"
            Invoke-Checked $link @('-a', $address, '-s', $file)
        }
    }
}
