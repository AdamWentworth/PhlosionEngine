# Material fixture capture matrix runner.
#
# Captures three authored cases on each native API for both the standalone
# runtime host and the real Phlosion Editor project plugin,
# verifies the process/capture/parity evidence, and validates the images into a
# machine-readable matrix plus a contact sheet.
#
# Requires Windows PowerShell 5.1+ or PowerShell 7+.

[CmdletBinding()]
param(
    [string]$EngineRoot = '',
    [string]$BuildDirectory = '',
    [string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('qt', 'legacy')][string]$EditorHost = 'qt',
    [string]$ArtifactsRoot = 'artifacts/m1-j/matrix',
    [string]$RunId = (Get-Date -Format 'yyyyMMdd-HHmmss'),
    [string[]]$Apis = @(& (Join-Path $PSScriptRoot "../Get-ProjectRenderers.ps1")),
    [string[]]$Hosts = @('runtime', 'editor'),
    [int]$RuntimeScreenshotFrame = 4,
    [int]$EditorScreenshotFrame = 6,
    [int]$EditorFrames = 12,
    [int]$RuntimeWidth = 640,
    [int]$RuntimeHeight = 360,
    [int]$ProcessTimeoutSeconds = 180,
    [string]$ExpectedBaseline = ''
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($EngineRoot)) {
    $EngineRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
}
$processModule = Join-Path $PSScriptRoot '..\public_asset_fixture\FixtureProcess.psm1'
Import-Module (Resolve-Path -LiteralPath $processModule).Path -Force

$allowedApis = if ($EditorHost -eq 'qt') { @('vulkan', 'd3d12') } else { @('opengl', 'vulkan', 'd3d12') }
$allowedHosts = @('runtime', 'editor')
$approvedThresholds = @{
    mae = 0.01
    rmse = 0.08
    changed_ratio = 0.05
    channel_tolerance = 8
}

if ($Apis.Count -eq 0) { throw 'At least one native API is required.' }
if ($Hosts.Count -eq 0) { throw 'At least one host is required.' }
if (($Apis | Select-Object -Unique).Count -ne $Apis.Count) {
    throw 'API arguments must be unique.'
}
if (($Hosts | Select-Object -Unique).Count -ne $Hosts.Count) {
    throw 'Host arguments must be unique.'
}
foreach ($api in $Apis) {
    if ($allowedApis -notcontains $api) { throw "Unsupported native API: $api" }
}
foreach ($hostName in $Hosts) {
    if ($allowedHosts -notcontains $hostName) {
        throw "Unsupported fixture host: $hostName"
    }
}
if ($RuntimeScreenshotFrame -lt 3) {
    throw 'RuntimeScreenshotFrame must be at least 3.'
}
if ($EditorScreenshotFrame -lt 4) {
    throw 'EditorScreenshotFrame must be at least 4.'
}
if ($EditorFrames -le $EditorScreenshotFrame) {
    throw 'EditorFrames must exceed EditorScreenshotFrame.'
}
if ($ProcessTimeoutSeconds -lt 5) { throw 'ProcessTimeoutSeconds must be at least 5.' }
if ($RunId -notmatch '^[A-Za-z0-9._-]+$') {
    throw "RunId contains unsupported characters: $RunId"
}
if ($Configuration -notmatch '^[A-Za-z0-9._-]+$') {
    throw "Configuration contains unsupported characters: $Configuration"
}
if (-not [string]::IsNullOrWhiteSpace($ExpectedBaseline) -and
    $ExpectedBaseline -notmatch '^[0-9a-fA-F]{7,40}$') {
    throw "ExpectedBaseline must be a hexadecimal revision: $ExpectedBaseline"
}

$engineRootPath = (Resolve-Path -LiteralPath $EngineRoot).Path
if (!$BuildDirectory) { $BuildDirectory = if ($EditorHost -eq 'qt') { 'build' } else { 'build-presentation' } }
$buildOutput = Join-Path $engineRootPath (Join-Path $BuildDirectory $Configuration)
$runtimeExe = Join-Path $buildOutput 'MaterialFixtureRuntime.exe'
$editorExe = Join-Path $buildOutput $(if ($EditorHost -eq 'qt') { 'qt-editor/PhlosionQtEditor.exe' } else { 'PhlosionEditor.exe' })
$guardExe = Join-Path $buildOutput 'MaterialFixtureGuard.exe'
$pluginDll = Join-Path $buildOutput 'MaterialFixtureEditorPlugin.dll'

foreach ($required in @($runtimeExe, $editorExe, $guardExe, $pluginDll)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Required fixture artifact is missing: $required"
    }
}

# Authored case catalog: name plus the logical frame each case presents.
$cases = @(
    @{ Name = 'authored-maps'; Frame = 0 },
    @{ Name = 'empty-image-bytes'; Frame = 60 },
    @{ Name = 'absent-maps'; Frame = 120 }
)

$artifactsRootPath = if ([System.IO.Path]::IsPathRooted($ArtifactsRoot)) {
    $ArtifactsRoot
} else {
    Join-Path $engineRootPath $ArtifactsRoot
}
$runDirectory = Join-Path $artifactsRootPath $RunId
if (Test-Path -LiteralPath $runDirectory) {
    throw "Fixture run directory already exists; refusing to reuse stale captures: $runDirectory"
}
New-Item -ItemType Directory -Path $runDirectory | Out-Null

$descriptorPath = $null
if ($Hosts -contains 'editor') {
    $projectDirectory = Join-Path $runDirectory 'project'
    $pluginDirectory = Join-Path $projectDirectory (Join-Path '.phlosion/editor' $Configuration)
    New-Item -ItemType Directory -Path $pluginDirectory -Force | Out-Null
    Copy-Item -LiteralPath $pluginDll `
        -Destination (Join-Path $pluginDirectory 'MaterialFixtureEditorPlugin.dll')

    $descriptorPath = Join-Path $projectDirectory 'phlosion.project.json'
    $descriptor = [ordered]@{
        schema_version = 2
        project_id = 'phlosion-material-fixture'
        display_name = 'Phlosion Material Fixture'
        content_mounts = @(
            [ordered]@{
                id = 'fixture'
                root = 'content'
                required = $true
            }
        )
        startup_scene = [ordered]@{ scene_id = 'fixture/material' }
        environments = @(
            [ordered]@{
                asset_id = 'fixture/environment'
                display_name = 'Synthetic Material Environment'
                kind = 'cooked'
                mount = 'fixture'
                path = 'scenes/fixture.phscene'
            }
        )
        scenes = @(
            [ordered]@{
                scene_id = 'fixture/material'
                display_name = 'Public Material Fixture'
                category = 'Fixture'
                environment_asset_id = 'fixture/environment'
                status = 'implemented'
            }
        )
        editor_plugin = [ordered]@{
            library = 'MaterialFixtureEditorPlugin'
            directory = '.phlosion/editor/{config}'
        }
    }
    [System.IO.File]::WriteAllText(
        $descriptorPath,
        ($descriptor | ConvertTo-Json -Depth 8),
        [System.Text.UTF8Encoding]::new($false))
}

function Get-FixtureFileIdentity([string]$Path) {
    $item = Get-Item -LiteralPath $Path
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    return [ordered]@{
        path = $item.FullName
        sha256 = $hash
        bytes = [uint64]$item.Length
        last_write_utc = $item.LastWriteTimeUtc.ToString('o')
    }
}

function Get-FixtureBackendDisplayName([string]$Api) {
    switch ($Api) {
        'opengl' { return 'OpenGL' }
        'vulkan' { return 'Vulkan' }
        'd3d12' { return 'D3D12' }
        default { return $Api }
    }
}

$sourceRevision = (& git -C $engineRootPath rev-parse HEAD | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $sourceRevision -notmatch '^[0-9a-fA-F]{7,40}$') {
    throw 'Could not resolve the engine source revision.'
}
if ([string]::IsNullOrWhiteSpace($ExpectedBaseline)) {
    $expectedBaselineRevision = $sourceRevision
} else {
    $resolved = (& git -C $engineRootPath rev-parse --verify "$ExpectedBaseline^{commit}" | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $resolved -notmatch '^[0-9a-fA-F]{40}$') {
        throw "Could not resolve ExpectedBaseline '$ExpectedBaseline' to a commit."
    }
    if ($resolved -ne $sourceRevision) {
        throw "Engine revision $sourceRevision is not the expected baseline $ExpectedBaseline"
    }
    $expectedBaselineRevision = $resolved
}
$sourceStatus = @(& git -C $engineRootPath status --porcelain)
$sourceDirty = $sourceStatus.Count -gt 0

$binaries = [ordered]@{
    runtime = Get-FixtureFileIdentity $runtimeExe
    editor = Get-FixtureFileIdentity $editorExe
    plugin = Get-FixtureFileIdentity $pluginDll
    guard = Get-FixtureFileIdentity $guardExe
}

$entries = New-Object System.Collections.Generic.List[object]
$failures = New-Object System.Collections.Generic.List[string]

# Captures one matrix entry. The runtime pass is given the viewport dimensions
# derived from the editor capture so the two hosts can be compared pixel-wise
# with the approved thresholds.
function Invoke-MaterialFixtureCapture {
    param(
        [string]$hostName,
        [string]$api,
        [hashtable]$case,
        [int]$CaptureWidth = 0,
        [int]$CaptureHeight = 0
    )
            $caseName = $case.Name
            $caseFrame = [int]$case.Frame
            $caseDirectory = Join-Path $runDirectory (Join-Path $hostName (Join-Path $api $caseName))
            New-Item -ItemType Directory -Path $caseDirectory -Force | Out-Null
            $capturePath = Join-Path $caseDirectory 'capture.png'
            $handshakePath = Join-Path $caseDirectory 'handshake.json'
            $stdoutPath = Join-Path $caseDirectory 'stdout.log'
            $stderrPath = Join-Path $caseDirectory 'stderr.log'
            $metricsPath = Join-Path $caseDirectory 'metrics.json'
            $stateDirectory = Join-Path $caseDirectory 'state'
            $label = "$hostName/$api/$caseName"

            $screenshotFrame = if ($hostName -eq 'runtime') {
                $RuntimeScreenshotFrame
            } else {
                $EditorScreenshotFrame
            }
            $environmentOverrides = @{
                PHLOSION_MATERIAL_FIXTURE_API = $api
                PHLOSION_MATERIAL_FIXTURE_CASE = $caseName
                PHLOSION_MATERIAL_FIXTURE_LOGICAL_FRAME = "$caseFrame"
                PHLOSION_MATERIAL_FIXTURE_HANDSHAKE = $handshakePath
                PHLOSION_BACKEND_SCREENSHOT_PATH = $capturePath
                PHLOSION_BACKEND_SCREENSHOT_FRAME = "$screenshotFrame"
                PHLOSION_BACKEND_SCREENSHOT_DEFER = '0'
                PHLOSION_PARITY_CONTRACT_FATAL = '1'
            }

            $runStarted = (Get-Date).ToUniversalTime()
            if ($hostName -eq 'runtime') {
                $processResult = Invoke-FixtureProcess `
                    -FilePath $runtimeExe `
                    -Arguments @(
                        "--api=$api",
                        "--case=$caseName",
                        "--handshake=$handshakePath",
                        "--screenshot-frame=$screenshotFrame",
                        "--width=$CaptureWidth",
                        "--height=$CaptureHeight") `
                    -WorkingDirectory $engineRootPath `
                    -EnvironmentOverrides $environmentOverrides `
                    -TimeoutSeconds $ProcessTimeoutSeconds
            } else {
                New-Item -ItemType Directory -Path $stateDirectory -Force | Out-Null
                $arguments = @(
                    "--project=$descriptorPath",
                    "--renderer=$api",
                    '--hidden',
                    "--state-directory=$stateDirectory",
                    '--fixed-delta=0.016666667',
                    "--frames=$EditorFrames",
                    "--metrics-output=$metricsPath")
                if ($EditorHost -eq 'qt') { $arguments += "--viewport-size=$($RuntimeWidth)x$RuntimeHeight" }
                $processResult = Invoke-FixtureProcess `
                    -FilePath $editorExe `
                    -Arguments $arguments `
                    -WorkingDirectory $engineRootPath `
                    -EnvironmentOverrides $environmentOverrides `
                    -TimeoutSeconds $ProcessTimeoutSeconds
            }

            [System.IO.File]::WriteAllText($stdoutPath, $processResult.Stdout)
            [System.IO.File]::WriteAllText($stderrPath, $processResult.Stderr)

            if ($processResult.TimedOut) {
                $failures.Add("$label timed out after $ProcessTimeoutSeconds seconds")
            } elseif ($processResult.ExitCode -ne 0) {
                $failures.Add("$label exited with code $($processResult.ExitCode)")
            }

            $screenshotBackend = ''
            $observedFrame = -1
            $screenshotWidth = 0
            $screenshotHeight = 0
            if (-not (Test-Path -LiteralPath $capturePath)) {
                $failures.Add("$label produced no screenshot")
            } else {
                $captureItem = Get-Item -LiteralPath $capturePath
                if ($captureItem.LastWriteTimeUtc -lt $runStarted) {
                    $failures.Add("$label screenshot is stale")
                }
                $pngSize = Get-FixturePngSize $capturePath
                $screenshotWidth = $pngSize.Width
                $screenshotHeight = $pngSize.Height
            }
            if (-not (Test-Path -LiteralPath $handshakePath)) {
                $failures.Add("$label produced no handshake")
            }

            $combined = $processResult.Stdout + "`n" + $processResult.Stderr
            $records = @(Get-FixtureScreenshotRecords $combined)
            $display = Get-FixtureBackendDisplayName $api
            $failedRecords = @($records | Where-Object { $_.Status -eq 'FAILED' })
            $wroteRecords = @($records | Where-Object {
                $_.Status -eq 'WROTE' -and $_.Backend -eq $display
            })
            if ($failedRecords.Count -gt 0) {
                $failures.Add("$label reported a screenshot failure record")
            }
            if ($records.Count -ne 1 -or $wroteRecords.Count -ne 1) {
                $failures.Add("$label did not produce exactly one matching screenshot record")
            } else {
                $record = $wroteRecords[0]
                $screenshotBackend = $record.Backend
                $observedFrame = $record.Frame
                if ($record.Frame -ne $screenshotFrame) {
                    $failures.Add("$label observed capture frame $($record.Frame) does not match the requested $screenshotFrame")
                }
                if ([System.IO.Path]::GetFullPath($record.Path) -ne [System.IO.Path]::GetFullPath($capturePath)) {
                    $failures.Add("$label screenshot record path does not match the requested capture path")
                }
                if ($record.Width -ne $screenshotWidth -or $record.Height -ne $screenshotHeight) {
                    $failures.Add("$label screenshot record dimensions do not match the PNG")
                }
            }
            if ($combined -notmatch [regex]::Escape("[ParityContract][$display] PASS")) {
                $failures.Add("$label did not report a passing parity contract for $display")
            }
            if ($combined -match [regex]::Escape("[ParityContract][$display] FAIL")) {
                $failures.Add("$label reported a failing parity contract for $display")
            }
            if ($combined -match 'using OpenGL compatibility mode') {
                $failures.Add("$label reported a renderer fallback to OpenGL")
            }
            if (-not (Test-Path -LiteralPath $handshakePath)) {
                $failures.Add("$label has no handshake to check the shared sample identity")
            } else {
                try {
                    $handshake = Get-Content -LiteralPath $handshakePath -Raw | ConvertFrom-Json
                    $expectedIdentity = "phlosion-material-fixture-v1/$caseName"
                    if ($handshake.sample_identity -ne $expectedIdentity) {
                        $failures.Add("$label handshake sample identity is '$($handshake.sample_identity)'")
                    }
                    if ($handshake.host -ne $hostName) {
                        $failures.Add("$label handshake host is '$($handshake.host)'")
                    }
                    if ($handshake.logical_frame -ne $caseFrame) {
                        $failures.Add("$label handshake logical frame is '$($handshake.logical_frame)'")
                    }
                } catch {
                    $failures.Add("$label handshake could not be parsed: $($_.Exception.Message)")
                }
            }

            if ($hostName -eq 'editor') {
                if (-not (Test-Path -LiteralPath $metricsPath)) {
                    $failures.Add("$label produced no editor metrics")
                } else {
                    try {
                        $metrics = Get-Content -LiteralPath $metricsPath -Raw | ConvertFrom-Json
                        if ($metrics.renderer.backend -ne $api) {
                            $failures.Add("$label editor metrics backend is $($metrics.renderer.backend)")
                        }
                        if ([int]$metrics.capture.frames -lt $EditorFrames) {
                            $failures.Add("$label editor metrics frame count is below the requested frames")
                        }
                    } catch {
                        $failures.Add("$label editor metrics could not be parsed: $($_.Exception.Message)")
                    }
                }
            }

            $viewportWidth = 0
            $viewportHeight = 0
            if (Test-Path -LiteralPath $handshakePath) {
                try {
                    $handshakeDocument =
                        Get-Content -LiteralPath $handshakePath -Raw | ConvertFrom-Json
                    if ($null -ne $handshakeDocument.surface) {
                        $viewportWidth = [int]$handshakeDocument.surface.width
                        $viewportHeight = [int]$handshakeDocument.surface.height
                    }
                } catch {
                    $failures.Add("$label handshake surface could not be parsed: $($_.Exception.Message)")
                }
            }

            Write-Host "[MaterialFixture][Runner] $label exit=$($processResult.ExitCode) frame=$observedFrame"
            return [ordered]@{
                host = $hostName
                api = $api
                case = $caseName
                png = $capturePath
                handshake = $handshakePath
                stdout = $stdoutPath
                stderr = $stderrPath
                metrics = $metricsPath
                exit_code = $processResult.ExitCode
                requested_capture_frame = $screenshotFrame
                screenshot_backend = $screenshotBackend
                observed_capture_frame = $observedFrame
                screenshot_size = @($screenshotWidth, $screenshotHeight)
                logical_frame = $caseFrame
                viewport_width = $viewportWidth
                viewport_height = $viewportHeight
            }
}

foreach ($api in $Apis) {
    foreach ($case in $cases) {
        $caseName = $case.Name
        $editorEntry = $null
        $runtimeWidth = $RuntimeWidth
        $runtimeHeight = $RuntimeHeight
        if ($Hosts -contains 'editor') {
            $editorEntry = Invoke-MaterialFixtureCapture `
                -hostName 'editor' -api $api -case $case
            $entries.Add($editorEntry)
            if ([int]$editorEntry.viewport_width -le 0 -or
                [int]$editorEntry.viewport_height -le 0) {
                $failures.Add("$api/$caseName editor viewport is not measurable")
            } else {
                $runtimeWidth = [int]$editorEntry.viewport_width
                $runtimeHeight = [int]$editorEntry.viewport_height
            }
        }
        if ($Hosts -contains 'runtime') {
            $runtimeEntry = Invoke-MaterialFixtureCapture `
                -hostName 'runtime' -api $api -case $case `
                -CaptureWidth $runtimeWidth -CaptureHeight $runtimeHeight
            $entries.Add($runtimeEntry)
            if ($null -ne $editorEntry -and
                (([int]$runtimeEntry.viewport_width -ne [int]$editorEntry.viewport_width) -or
                 ([int]$runtimeEntry.viewport_height -ne [int]$editorEntry.viewport_height))) {
                $failures.Add("$api/$caseName runtime viewport does not match the editor viewport")
            }
        }
    }
}

$manifestPath = Join-Path $runDirectory 'manifest.json'
$matrixPath = Join-Path $runDirectory 'matrix.json'
$sheetPath = Join-Path $runDirectory 'contact-sheet.png'
$manifest = [ordered]@{
    run_id = $RunId
    engine_root = $engineRootPath
    build_directory = $BuildDirectory
    configuration = $Configuration
    editor_host = $EditorHost
    generated_utc = (Get-Date).ToUniversalTime().ToString('o')
    powershell_version = $PSVersionTable.PSVersion.ToString()
    dotnet_version = [System.Environment]::Version.ToString()
    source_revision = $sourceRevision
    source_baseline = $expectedBaselineRevision
    source_dirty = $sourceDirty
    source_status = $sourceStatus
    editor_frames = $EditorFrames
    capture_frames = [ordered]@{
        runtime = $RuntimeScreenshotFrame
        editor = $EditorScreenshotFrame
    }
    process_timeout_seconds = $ProcessTimeoutSeconds
    binaries = $binaries
    thresholds = $approvedThresholds
    entries = $entries
}
[System.IO.File]::WriteAllText(
    $manifestPath,
    ($manifest | ConvertTo-Json -Depth 10),
    [System.Text.UTF8Encoding]::new($false))

$guardLog = Join-Path $runDirectory 'guard.log'
$guardResult = Invoke-FixtureProcess `
    -FilePath $guardExe `
    -Arguments @(
        'matrix',
        "--manifest=$manifestPath",
        "--out=$matrixPath",
        "--sheet=$sheetPath",
        '--require-complete') `
    -WorkingDirectory $engineRootPath `
    -TimeoutSeconds 600
[System.IO.File]::WriteAllText(
    $guardLog,
    ($guardResult.Stdout + "`n" + $guardResult.Stderr))
if ($guardResult.TimedOut) {
    $failures.Add('guard matrix timed out')
} elseif ($guardResult.ExitCode -ne 0) {
    $failures.Add("guard matrix exited with code $($guardResult.ExitCode)")
}

if ($failures.Count -gt 0) {
    foreach ($failure in $failures) {
        Write-Error $failure -ErrorAction Continue
    }
    Write-Host "[MaterialFixture][Runner] FAILED run=$RunId artifacts=$runDirectory"
    exit 1
}

Write-Host "[MaterialFixture][Runner] PASS run=$RunId artifacts=$runDirectory"
Write-Host "[MaterialFixture][Runner] matrix=$matrixPath"
Write-Host "[MaterialFixture][Runner] sheet=$sheetPath"
exit 0
