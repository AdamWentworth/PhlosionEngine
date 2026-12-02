[CmdletBinding()]
param(
    [switch]$Qt,
    [switch]$LegacyPicker,
    [string[]]$ShortcutDirectory = @()
)

$ErrorActionPreference = 'Stop'
if ($Qt -and $LegacyPicker) { throw 'Choose either -Qt or -LegacyPicker.' }
$engineRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$launcher = Join-Path $PSScriptRoot 'Launch-EditorPicker.ps1'
$editorIcon = Join-Path $PSScriptRoot 'branding/phlosion-mark.ico'
$powershell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
if (-not (Test-Path -LiteralPath $launcher -PathType Leaf)) { throw "Missing launcher: $launcher" }
if (-not (Test-Path -LiteralPath $powershell -PathType Leaf)) { throw "Missing Windows PowerShell: $powershell" }
if (-not (Test-Path -LiteralPath $editorIcon -PathType Leaf)) { throw "Missing Phlosion icon: $editorIcon" }
$name = 'Phlosion Editor'
$arguments = "-NoProfile -STA -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$launcher`""
if ($LegacyPicker) {
    $name = 'Phlosion Legacy Picker'
    $arguments += ' -LegacyPicker'
} else {
    $editor = Join-Path $engineRoot 'build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe'
    if (-not (Test-Path -LiteralPath $editor -PathType Leaf)) {
        throw "Build the Qt editor with cmake --build --preset qt-editor. Expected: $editor"
    }
    if ($Qt) {
        $name = 'Phlosion Qt Editor'
        $arguments += ' -Qt'
    }
}

$shell = New-Object -ComObject WScript.Shell
$targets = if ($ShortcutDirectory.Count) { $ShortcutDirectory } else {
    [Environment]::GetFolderPath('DesktopDirectory')
    [Environment]::GetFolderPath('Programs')
}
foreach ($directory in $targets) {
    if (-not $directory) { throw 'Windows did not provide a shortcut folder.' }
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    $path = Join-Path $directory "$name.lnk"
    $shortcut = $shell.CreateShortcut($path)
    $shortcut.TargetPath = $powershell
    $shortcut.Arguments = $arguments
    $shortcut.WorkingDirectory = $engineRoot
    $shortcut.Description = 'Choose a game project and open Phlosion Editor'
    $shortcut.IconLocation = "$editorIcon,0"
    $shortcut.Save()
    Write-Output $path
}
