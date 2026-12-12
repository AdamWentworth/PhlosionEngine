[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Cooker)
$ErrorActionPreference = 'Stop'
$prepare = Join-Path $PSScriptRoot '../tools/render/PrepareShaderPackage.ps1'
$parent = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path
$name = 'Phlosion shader test ' + [Guid]::NewGuid().ToString('N')
$work = (New-Item -ItemType Directory -Path (Join-Path $parent $name)).FullName

# Three FXC requests with different content. Capture one again in both sets.
$keys = 'c476b9fa9b934842', 'bb908cfa96782003', 'b44163fa92b61858'
function Write-TestShaderRequests([string]$Folder, [int]$First) {
    New-Item -ItemType Directory -Path $Folder | Out-Null
    foreach ($index in $First, ($First + 1)) {
        $key = $keys[$index]
        @{
            schema = 1
            source = "float4 main(float4 v:POSITION):SV_Position{return v*$($index+1);}"
            entry = 'main'
            target = 'vs_5_0'
            flags1 = 0
            flags2 = 0
            compiler_policy = 'fxc-sm5-v1'
            key = $key
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Folder "$key.json") -Encoding ASCII
    }
}
$original = $env:PHLOSION_PREPARED_SHADER_DIR
$cache = $env:PHLOSION_SHADER_CACHE_DIR
try {
    $env:PHLOSION_PREPARED_SHADER_DIR = "$work/unused"
    $env:PHLOSION_SHADER_CACHE_DIR = "$work/cache"
    $first = "$work/first"
    $next = "$work/next"
    $base = "$work/base"
    $candidate = "$work/candidate"
    Write-TestShaderRequests $first 0
    Write-TestShaderRequests $next 1
    & $prepare -Recipes $first -Cooker $Cooker -Output $base
    & $prepare -Recipes $next -Cooker $Cooker -BasePackage $base -Output $candidate
    if ($env:PHLOSION_PREPARED_SHADER_DIR -ne "$work/unused") { throw 'Base override leaked' }
    $merged = Get-Content "$candidate/manifest.json" -Raw | ConvertFrom-Json
    if ($merged.inheritedCount -ne 2 -or $merged.addedCount -ne 1 -or
        $merged.baseManifestSha256 -ne (Get-FileHash "$base/manifest.json").Hash) {
        throw 'Wrong base or shader counts'
    }
    foreach ($key in $keys) {
        $path = "d3d12/$key.shader"
        $hash = (Get-FileHash "$candidate/$path").Hash
        if ($hash -ne $merged.files.$path) { throw "Missing shader hash for $key" }
        if ($key -ne $keys[2] -and $hash -ne (Get-FileHash "$base/$path").Hash) {
            throw "Inherited bytecode changed for $key"
        }
    }
    & $Cooker --verify $first $candidate
    if ($LASTEXITCODE) { throw 'Earlier shader requests failed' }
    & $prepare -Recipes $first -Cooker $Cooker -BasePackage $candidate -Output "$work/unchanged"
    $same = Get-Content "$work/unchanged/manifest.json" -Raw | ConvertFrom-Json
    if ($same.addedCount -ne 0 -or $same.inheritedCount -ne 3) { throw 'Repeated import added shaders' }
    # A corrupt record for a requested key must not be silently replaced.
    [IO.File]::WriteAllBytes("$candidate/d3d12/$($keys[1]).shader", [byte[]](1, 2, 3))
    & $Cooker --add-missing $next $candidate
    if ($LASTEXITCODE -eq 0) { throw 'Cooker accepted invalid inherited shader' }
    Add-Content -LiteralPath "$base/d3d12/$($keys[0]).shader" -Value 'damaged'
    try {
        & $prepare -Recipes $next -Cooker $Cooker -BasePackage $base -Output "$work/rejected"
        throw 'Damaged base package accepted'
    } catch {
        if ($_.Exception.Message -notlike 'Base shader hash mismatch*') { throw }
    }
    if (Test-Path -LiteralPath "$work/rejected/manifest.json") { throw 'Failed cook announced a package' }
} finally {
    $env:PHLOSION_PREPARED_SHADER_DIR = $original
    $env:PHLOSION_SHADER_CACHE_DIR = $cache
    if ((Resolve-Path -LiteralPath $work).Path -eq (Join-Path $parent $name)) {
        Remove-Item -LiteralPath $work -Recurse -Force
    }
}
