# Shared timeout contract for the fixture launchers. Use the same PowerShell
# as the harness so Windows PowerShell and pwsh exercise their own runtimes.
param([Parameter(Mandatory = $true)][string]$WorkRoot)

$ErrorActionPreference = 'Stop'
$hostPath = [System.Diagnostics.Process]::GetCurrentProcess().MainModule.FileName
$childPath = Join-Path $WorkRoot 'child.ps1'
$grandchildPath = Join-Path $WorkRoot 'grandchild.ps1'
$markerPath = Join-Path $WorkRoot 'marker.txt'
$pidPath = Join-Path $WorkRoot 'grandchild.pid'
$grandchildScript = @'
$ErrorActionPreference = 'Stop'
Set-Content -LiteralPath (Join-Path $PSScriptRoot 'grandchild.pid') -Value $PID
Start-Sleep -Seconds 4
Set-Content -LiteralPath (Join-Path $PSScriptRoot 'marker.txt') -Value alive
'@
$childScript = @'
$ErrorActionPreference = 'Stop'
$grandchild = Join-Path $PSScriptRoot 'grandchild.ps1'
$launch = @{
    FilePath = [System.Diagnostics.Process]::GetCurrentProcess().MainModule.FileName
    ArgumentList = @('-NoProfile', '-NonInteractive', '-File', ('"' + $grandchild + '"'))
}
if ($env:OS -eq 'Windows_NT') {
    $launch.WindowStyle = 'Hidden'
} else {
    $launch.NoNewWindow = $true
}
Start-Process @launch
Start-Sleep -Seconds 60
'@
[System.IO.File]::WriteAllText($grandchildPath, $grandchildScript)
[System.IO.File]::WriteAllText($childPath, $childScript)

$result = Invoke-FixtureProcess -FilePath $hostPath -TimeoutSeconds 2 `
    -Arguments @('-NoProfile', '-NonInteractive', '-File', $childPath)
if (-not $result.TimedOut) {
    throw "Expected the child process to time out. $($result.Stderr)"
}
if (-not (Test-Path -LiteralPath $pidPath)) {
    throw "Grandchild did not start before timeout. $($result.Stderr)"
}
$grandchildId = [int](Get-Content -LiteralPath $pidPath -Raw)
Start-Sleep -Seconds 7
if (Test-Path -LiteralPath $markerPath) {
    throw 'Timed-out process tree was not cleaned up.'
}
if (Get-Process -Id $grandchildId -ErrorAction SilentlyContinue) {
    throw 'Grandchild process survived the timeout cleanup.'
}
