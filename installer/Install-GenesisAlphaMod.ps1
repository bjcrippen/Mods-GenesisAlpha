#Requires -Version 5.1
$ErrorActionPreference = 'Stop'

function Write-Step([string]$Message) { Write-Host "[Genesis Alpha Mod] $Message" }

function Find-GenesisGameRoot {
    $candidates = @(
        'D:\SteamLibrary\steamapps\common\Genesis Alpha One',
        'C:\Program Files (x86)\Steam\steamapps\common\Genesis Alpha One'
    )
    $vdf = 'C:\Program Files (x86)\Steam\steamapps\libraryfolders.vdf'
    if (Test-Path -LiteralPath $vdf) {
        $text = Get-Content -LiteralPath $vdf -Raw
        foreach ($m in [regex]::Matches($text, '"path"\s+"([^"]+)"')) {
            $lib = $m.Groups[1].Value -replace '\\\\', '\'
            $candidates += (Join-Path $lib 'steamapps\common\Genesis Alpha One')
        }
    }
    foreach ($path in ($candidates | Select-Object -Unique)) {
        $shipping = Join-Path $path 'Genesis\Binaries\Win64\Genesis-Win64-Shipping.exe'
        if (Test-Path -LiteralPath $shipping) { return $path }
    }
    throw 'Could not find Genesis Alpha One. Install it in Steam first.'
}

function Find-ModExecutable([string]$InstallerDir) {
    $paths = @(
        (Join-Path $InstallerDir 'GenesisAlphaMod.exe'),
        (Join-Path (Split-Path $InstallerDir -Parent) 'build\GenesisAlphaMod.exe')
    )
    foreach ($path in $paths) {
        if (Test-Path -LiteralPath $path) { return (Resolve-Path -LiteralPath $path).Path }
    }
    throw @"
GenesisAlphaMod.exe was not found.

Copy your built GenesisAlphaMod.exe into:
  $InstallerDir\GenesisAlphaMod.exe
then run this installer again.
"@
}

function Find-MsvcCompiler {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere)) { return $null }
    $install = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    if (-not $install) { return $null }
    $vcvars = Join-Path $install 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path -LiteralPath $vcvars)) { return $null }
  return $vcvars
}

function Compile-GameLauncher([string]$Source, [string]$Output) {
    $vcvars = Find-MsvcCompiler
    if (-not $vcvars) {
        throw 'Visual Studio C++ build tools are required to compile the game launcher.'
    }
    $outDir = Split-Path $Output -Parent
    if (-not (Test-Path -LiteralPath $outDir)) { New-Item -ItemType Directory -Path $outDir -Force | Out-Null }
    $cmd = @"
call "$vcvars" >nul && cl /nologo /EHsc /O2 "$Source" /Fe:"$Output" /link /SUBSYSTEM:WINDOWS
"@
    cmd /c $cmd | Out-Null
    if (-not (Test-Path -LiteralPath $Output)) {
        throw 'Failed to compile GenesisGameLauncher.exe from GameLauncher.cpp.'
    }
}

$installerDir = $PSScriptRoot
$gameRoot = Find-GenesisGameRoot
$modDir = Join-Path $gameRoot 'GenesisAlphaMod'
$configDir = Join-Path $modDir 'config'
$modExeSrc = Find-ModExecutable $installerDir
$steamDll = Join-Path $gameRoot 'Engine\Binaries\ThirdParty\Steamworks\Steamv142\Win64\steam_api64.dll'

Write-Step "Installing into $modDir"
New-Item -ItemType Directory -Path $configDir -Force | Out-Null
Copy-Item -LiteralPath $modExeSrc -Destination (Join-Path $modDir 'GenesisAlphaMod.exe') -Force
Set-Content -LiteralPath (Join-Path $modDir 'steam_appid.txt') -Value '712190' -NoNewline
$ini = @"
# Installed by Genesis Alpha Mod installer
listen_port=27015
heartbeat_seconds=0.5
link_timeout_seconds=1.5
retry_initial_seconds=0.5
retry_max_seconds=5
advertise_ip=
steam_dll=$steamDll
session_file=last_peer.txt
"@
Set-Content -LiteralPath (Join-Path $configDir 'ModNetwork.ini') -Value $ini -Encoding UTF8

$launcherBuilt = Join-Path $env:TEMP 'GenesisGameLauncher.exe'
Compile-GameLauncher -Source (Join-Path $installerDir 'GameLauncher.cpp') -Output $launcherBuilt

$genesisExe = Join-Path $gameRoot 'Genesis.exe'
$backupExe = Join-Path $gameRoot 'Genesis.exe.original'
$marker = Join-Path $modDir 'installed.marker'
if (-not (Test-Path -LiteralPath $backupExe)) {
    if (-not (Test-Path -LiteralPath $genesisExe)) { throw 'Genesis.exe is missing from the game folder.' }
    Copy-Item -LiteralPath $genesisExe -Destination $backupExe -Force
    Write-Step 'Backed up Genesis.exe to Genesis.exe.original'
}
Copy-Item -LiteralPath $launcherBuilt -Destination $genesisExe -Force
Set-Content -LiteralPath $marker -Value (Get-Date -Format o)
Write-Step 'Installed launcher as Genesis.exe (starts the mod, then the game).'
Write-Step 'Done. Launch Genesis Alpha One from Steam as usual.'
Write-Step 'Read installer\PLAYER_GUIDE.txt for multiplayer steps.'