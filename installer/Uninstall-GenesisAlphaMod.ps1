#Requires -Version 5.1
$ErrorActionPreference = 'Stop'

function Find-GenesisGameRoot {
    $paths = @(
        'D:\SteamLibrary\steamapps\common\Genesis Alpha One',
        'C:\Program Files (x86)\Steam\steamapps\common\Genesis Alpha One'
    )
    foreach ($path in $paths) {
        if (Test-Path -LiteralPath (Join-Path $path 'Genesis.exe.original')) { return $path }
    }
    throw 'No installed mod found (Genesis.exe.original missing).'
}

$gameRoot = Find-GenesisGameRoot
$genesis = Join-Path $gameRoot 'Genesis.exe'
$backup = Join-Path $gameRoot 'Genesis.exe.original'
$modDir = Join-Path $gameRoot 'GenesisAlphaMod'

Copy-Item -LiteralPath $backup -Destination $genesis -Force
if (Test-Path -LiteralPath $modDir) { Remove-Item -LiteralPath $modDir -Recurse -Force }
Write-Host '[Genesis Alpha Mod] Restored Genesis.exe and removed GenesisAlphaMod folder.'