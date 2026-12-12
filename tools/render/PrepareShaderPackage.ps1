[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Recipes,
    [Parameter(Mandatory=$true)][string]$Cooker,
    [Parameter(Mandatory=$true)][string]$Output,
    [string]$BasePackage
)
$ErrorActionPreference = 'Stop'
$recipeRoot = (Resolve-Path -LiteralPath $Recipes).Path
$cookerPath = (Resolve-Path -LiteralPath $Cooker).Path
$outputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$inputs = @(Get-ChildItem -LiteralPath $recipeRoot -Filter '*.json' -File)
if (!$inputs.Count) { throw 'No captured shader recipes were found.' }
$files = [ordered]@{}
$arguments = @($recipeRoot, $outputRoot)
if ($BasePackage) {
    $baseRoot = (Resolve-Path -LiteralPath $BasePackage).Path
    $baseManifest = Join-Path $baseRoot 'manifest.json'
    $baseHash = (Get-FileHash -LiteralPath $baseManifest -Algorithm SHA256).Hash.ToLowerInvariant()
    $base = Get-Content -LiteralPath $baseManifest -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($base.schema -ne 1 -or $base.kind -ne 'phlosion-prepared-hlsl' -or !$base.files) {
        throw 'Invalid base shader manifest.'
    }
    if ((Test-Path -LiteralPath $outputRoot) -or
        $outputRoot.StartsWith($baseRoot.TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Use a new output directory outside the base shader package.'
    }
    foreach ($file in $base.files.PSObject.Properties) {
        if ($file.Name -cnotmatch '^d3d12/[0-9a-f]{16}\.shader\z' -or $file.Value -cnotmatch '^[0-9a-f]{64}\z') {
            throw "Invalid base shader entry: $($file.Name)"
        }
        $source = Join-Path $baseRoot $file.Name
        if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $file.Value) {
            throw "Base shader hash mismatch: $($file.Name)"
        }
        $files[$file.Name] = $file.Value
    }
    if (!$files.Count) { throw 'Empty base shader manifest.' }
    $baseCount = $files.Count
    New-Item -ItemType Directory -Path (Join-Path $outputRoot 'd3d12') -ErrorAction Stop | Out-Null
    $arguments = @('--add-missing') + $arguments
}

# Copy verified records first. A second compiler can emit different
# bytecode for the same request, so only cook requests missing from the base.
foreach ($relative in $files.Keys) {
    $destination = Join-Path $outputRoot $relative
    Copy-Item -LiteralPath (Join-Path $baseRoot $relative) -Destination $destination
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $files[$relative]) {
        throw "Inherited shader changed: $relative"
    }
}
& $cookerPath @arguments
if ($LASTEXITCODE -ne 0) { throw "Shader preparation failed with exit code $LASTEXITCODE" }
& $cookerPath --verify $recipeRoot $outputRoot
if ($LASTEXITCODE -ne 0) { throw "Prepared shader verification failed with exit code $LASTEXITCODE" }
foreach ($recipeFile in $inputs) {
    $recipe = Get-Content -LiteralPath $recipeFile.FullName -Raw | ConvertFrom-Json
    if ($recipe.schema -ne 1 -or $recipe.key -notmatch '^[0-9a-f]{16}$') {
        throw "Invalid shader recipe: $($recipeFile.Name)"
    }
    $relative = "d3d12/$($recipe.key).shader"
    $prepared = Join-Path $outputRoot $relative
    if (!(Test-Path -LiteralPath $prepared -PathType Leaf)) { throw "Missing prepared shader: $relative" }
    $hash = (Get-FileHash -LiteralPath $prepared -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($files.Contains($relative) -and $files[$relative] -ne $hash) { throw "Inherited shader changed: $relative" }
    $files[$relative] = $hash
}
$record = [ordered]@{
    schema = 1
    kind = 'phlosion-prepared-hlsl'
    files = $files
    recipeCount = $inputs.Count
    cookerSha256 = (Get-FileHash -LiteralPath $cookerPath -Algorithm SHA256).Hash.ToLowerInvariant()
    preparedUtc = [DateTime]::UtcNow.ToString('o')
}
if ($BasePackage) {
    $record.baseManifestSha256 = $baseHash
    $record.inheritedCount = $baseCount
    $record.addedCount = $files.Count - $baseCount
}
$manifest = Join-Path $outputRoot 'manifest.json'
$temp = Join-Path $outputRoot ("manifest." + [Guid]::NewGuid().ToString('N') + '.tmp')
$record | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $temp -Encoding UTF8
Move-Item -LiteralPath $temp -Destination $manifest -Force
Write-Output "Prepared $($files.Count) shaders. Ship manifest.json and d3d12; the reusable compiler cache stays outside the package."
