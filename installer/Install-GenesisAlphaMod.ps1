#Requires -Version 5.1
$ErrorActionPreference = 'Stop'

function Write-Step([string]$Message) { Write-Host "[Genesis Alpha Mod] $Message" }

function Test-GenesisGameRoot([string]$Root) {
    if ([string]::IsNullOrWhiteSpace($Root) -or -not (Test-Path -LiteralPath $Root)) {
        return $false
    }
    $genesis = Join-Path $Root 'Genesis.exe'
    $shipping = Join-Path $Root 'Genesis\Binaries\Win64\Genesis-Win64-Shipping.exe'
    return (Test-Path -LiteralPath $genesis) -or (Test-Path -LiteralPath $shipping)
}

function Add-UniquePath([System.Collections.Generic.HashSet[string]]$Set, [string]$Path) {
    if ([string]::IsNullOrWhiteSpace($Path)) { return }
    try {
        $resolved = (Resolve-Path -LiteralPath $Path -ErrorAction Stop).Path.TrimEnd('\')
        if (Test-GenesisGameRoot $resolved) {
            [void]$Set.Add($resolved)
        }
    } catch { }
}

function Get-SteamInstallPaths {
    $paths = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $regKeys = @(
        'HKCU:\Software\Valve\Steam',
        'HKLM:\Software\Valve\Steam',
        'HKLM:\Software\WOW6432Node\Valve\Steam'
    )
    foreach ($key in $regKeys) {
        try {
            $installPath = (Get-ItemProperty -Path $key -Name InstallPath -ErrorAction Stop).InstallPath
            if ($installPath -and (Test-Path -LiteralPath $installPath)) {
                [void]$paths.Add($installPath.TrimEnd('\'))
            }
        } catch { }
    }
  foreach ($fallback in @(
        'C:\Program Files (x86)\Steam',
        'C:\Program Files\Steam',
        'D:\Steam',
        'E:\Steam'
    )) {
        if (Test-Path -LiteralPath $fallback) {
            [void]$paths.Add($fallback.TrimEnd('\'))
        }
    }
    return @($paths)
}

function Get-LibraryRootsFromSteam([string]$SteamRoot) {
    $roots = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    if (-not $SteamRoot) { return @() }
    [void]$roots.Add($SteamRoot.TrimEnd('\'))
    $vdf = Join-Path $SteamRoot 'steamapps\libraryfolders.vdf'
    if (Test-Path -LiteralPath $vdf) {
        $text = Get-Content -LiteralPath $vdf -Raw
        foreach ($m in [regex]::Matches($text, '"path"\s+"([^"]+)"')) {
            $lib = $m.Groups[1].Value -replace '\\\\', '\'
            if ($lib) { [void]$roots.Add($lib.TrimEnd('\')) }
        }
    }
    return @($roots)
}

function Get-InstallHintRoots {
    $hints = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $drives = [System.IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.DriveType -eq 'Fixed' } | ForEach-Object { $_.Name.TrimEnd('\') }
    foreach ($drive in $drives) {
        $common = Join-Path $drive 'SteamLibrary\steamapps\common\Genesis Alpha One'
        if (Test-Path -LiteralPath $common) {
            $marker = Join-Path $common 'GenesisAlphaMod\installed.marker'
            $backup = Join-Path $common 'Genesis.exe.original'
            if ((Test-Path -LiteralPath $marker) -or (Test-Path -LiteralPath $backup)) {
                [void]$hints.Add($common)
            }
        }
        $alt = Join-Path $drive 'Steam\steamapps\common\Genesis Alpha One'
        if (Test-Path -LiteralPath $alt) {
            $marker = Join-Path $alt 'GenesisAlphaMod\installed.marker'
            $backup = Join-Path $alt 'Genesis.exe.original'
            if ((Test-Path -LiteralPath $marker) -or (Test-Path -LiteralPath $backup)) {
                [void]$hints.Add($alt)
            }
        }
    }
    return @($hints)
}

function Find-AllGenesisGameRoots {
    $found = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)

    foreach ($hint in Get-InstallHintRoots) {
        Add-UniquePath $found $hint
    }

    foreach ($steamRoot in Get-SteamInstallPaths) {
        foreach ($library in Get-LibraryRootsFromSteam $steamRoot) {
            Add-UniquePath $found (Join-Path $library 'steamapps\common\Genesis Alpha One')
        }
    }

    $drives = [System.IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.DriveType -eq 'Fixed' } | ForEach-Object { $_.Name.TrimEnd('\') }
    foreach ($drive in $drives) {
        Add-UniquePath $found (Join-Path $drive 'SteamLibrary\steamapps\common\Genesis Alpha One')
        Add-UniquePath $found (Join-Path $drive 'Steam\steamapps\common\Genesis Alpha One')
    }

    Add-UniquePath $found 'C:\Program Files (x86)\Steam\steamapps\common\Genesis Alpha One'
    Add-UniquePath $found 'D:\SteamLibrary\steamapps\common\Genesis Alpha One'

    return @($found) | Sort-Object
}

function Initialize-ConfirmUi {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing
}

function Show-GenesisInstallConfirmDialog([string]$InitialPath, [string]$Body) {
    Initialize-ConfirmUi
    $form = New-Object System.Windows.Forms.Form
    $form.Text = 'Genesis Alpha Mod — confirm install folder'
    $form.ClientSize = New-Object System.Drawing.Size 690, 155
    $form.StartPosition = [System.Windows.Forms.FormStartPosition]::CenterScreen
    $form.FormBorderStyle = [System.Windows.Forms.FormBorderStyle]::FixedDialog
    $form.MaximizeBox = $false
    $form.MinimizeBox = $false
    $form.TopMost = $true

    $label = New-Object System.Windows.Forms.Label
    $label.Text = $Body
    $label.AutoSize = $false
    $label.Size = New-Object System.Drawing.Size 660, 36
    $label.Location = New-Object System.Drawing.Point 12, 12
    $form.Controls.Add($label)

    $textBox = New-Object System.Windows.Forms.TextBox
    $textBox.Text = $InitialPath
    $textBox.Size = New-Object System.Drawing.Size 660, 23
    $textBox.Location = New-Object System.Drawing.Point 12, 52
    $textBox.Anchor = 'Top, Left, Right'
    $form.Controls.Add($textBox)

    $yesButton = New-Object System.Windows.Forms.Button
    $yesButton.Text = 'Yes, install here'
    $yesButton.Size = New-Object System.Drawing.Size 130, 28
    $yesButton.Location = New-Object System.Drawing.Point 412, 88
    $yesButton.DialogResult = [System.Windows.Forms.DialogResult]::Yes
    $form.Controls.Add($yesButton)

    $noButton = New-Object System.Windows.Forms.Button
    $noButton.Text = 'No, cancel'
    $noButton.Size = New-Object System.Drawing.Size 120, 28
    $noButton.Location = New-Object System.Drawing.Point 552, 88
    $noButton.DialogResult = [System.Windows.Forms.DialogResult]::No
    $form.Controls.Add($noButton)

    $form.AcceptButton = $yesButton
    $form.CancelButton = $noButton

    $dialogResult = $form.ShowDialog()
    return @{
        Confirmed = ($dialogResult -eq [System.Windows.Forms.DialogResult]::Yes)
        Path      = $textBox.Text.Trim().Trim('"').TrimEnd('\')
    }
}

function Confirm-GenesisGameRoot([string]$SuggestedPath, [string]$IntroMessage) {
    Initialize-ConfirmUi
    $message = @"
$IntroMessage
Edit the folder below if needed, then click Yes to install or No to cancel.
"@.Trim()
    $current = $SuggestedPath
    while ($true) {
        $dialog = Show-GenesisInstallConfirmDialog -InitialPath $current -Body $message
        if (-not $dialog.Confirmed) {
            Write-Step 'Install cancelled. No files were changed.'
            exit 0
        }
        if ([string]::IsNullOrWhiteSpace($dialog.Path)) {
            [void][System.Windows.Forms.MessageBox]::Show(
                'Enter the folder that contains Genesis Alpha One.',
                'Genesis Alpha Mod',
                [System.Windows.Forms.MessageBoxButtons]::OK,
                [System.Windows.Forms.MessageBoxIcon]::Warning)
            continue
        }
        if (-not (Test-GenesisGameRoot $dialog.Path)) {
            [void][System.Windows.Forms.MessageBox]::Show(
                "That folder does not look like Genesis Alpha One.`n`nIt must contain Genesis.exe or Genesis\Binaries\Win64\Genesis-Win64-Shipping.exe.",
                'Genesis Alpha Mod',
                [System.Windows.Forms.MessageBoxButtons]::OK,
                [System.Windows.Forms.MessageBoxIcon]::Warning)
            $current = $dialog.Path
            continue
        }
        try {
            return (Resolve-Path -LiteralPath $dialog.Path -ErrorAction Stop).Path.TrimEnd('\')
        } catch {
            [void][System.Windows.Forms.MessageBox]::Show(
                'That path does not exist. Check the spelling and try again.',
                'Genesis Alpha Mod',
                [System.Windows.Forms.MessageBoxButtons]::OK,
                [System.Windows.Forms.MessageBoxIcon]::Warning)
            $current = $dialog.Path
        }
    }
}

function Choose-GenesisGameRoot {
    $installs = Find-AllGenesisGameRoots
    if ($installs.Count -eq 0) {
        Write-Host ''
        Write-Step 'Genesis Alpha One was not found automatically.'
        Write-Step 'A window will open so you can type your game folder path.'
        Write-Host ''
        return Confirm-GenesisGameRoot -SuggestedPath '' -IntroMessage 'We could not find Genesis Alpha One automatically.'
    }

    if ($installs.Count -eq 1) {
        Write-Host ''
        Write-Step 'Found Genesis Alpha One. Confirm the install folder in the window.'
        Write-Host "  $($installs[0])"
        Write-Host ''
        return Confirm-GenesisGameRoot -SuggestedPath $installs[0] -IntroMessage 'We found Genesis Alpha One at:'
    }

    Write-Host ''
    Write-Step 'Multiple Genesis Alpha One installs were found:'
    for ($i = 0; $i -lt $installs.Count; $i++) {
        Write-Host "  [$($i + 1)] $($installs[$i])"
    }
    Write-Host ''
    $chosen = $null
    while ($true) {
        $pickText = Read-Host "Enter the number to use (1-$($installs.Count))"
        $pick = 0
        if ([int]::TryParse($pickText, [ref]$pick) -and $pick -ge 1 -and $pick -le $installs.Count) {
            $chosen = $installs[$pick - 1]
            break
        }
        Write-Host 'That is not a valid number. Try again.'
    }
    Write-Host ''
    Write-Step 'Confirm or edit the install folder in the window.'
    return Confirm-GenesisGameRoot -SuggestedPath $chosen -IntroMessage 'You selected this install:'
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
$gameRoot = Choose-GenesisGameRoot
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