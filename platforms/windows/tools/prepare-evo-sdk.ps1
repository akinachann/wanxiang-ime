# Stage the verified MSVC EVO nightly snapshot. No fallback to rime/librime.
[CmdletBinding()]
param([string]$SnapshotDir)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$cache = Join-Path $root '.ci/evo-sdk'
if (-not $SnapshotDir) {
    & python (Join-Path $root '../../shared/tools/resolve-windows-evo-sdk.py') --output $cache
    if ($LASTEXITCODE -ne 0) { throw 'Could not resolve latest EVO SDK' }
} else {
    $cache = (Resolve-Path -LiteralPath $SnapshotDir).Path
}
$manifestPath = Join-Path $cache 'manifest.json'
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.repository -ne 'amzxyz/librime-evo' -or $manifest.commit -notmatch '^[a-f0-9]{40}$') {
    throw 'Unexpected EVO SDK source'
}
if (@($manifest.assets).Count -ne 2 -or (@($manifest.assets.arch | Sort-Object) -join ',') -ne 'x64,x86') {
    throw 'Expected exactly one x64 and one x86 MSVC SDK'
}
$receipt = [ordered]@{ engine_commit = $manifest.commit; repository = $manifest.repository; archives = @{}; dlls = @{} }
$headers = @{}
$versionInfo = $null
# The official Android build consumes these same two plugin source revisions.
function Assert-PluginRevision([string]$info, [string]$repo, [string]$expected) {
    if ($expected -notmatch '^[0-9a-f]{40}$') { throw "Invalid locked revision: $repo" }
    [string[]]$lines = @($info -split '\r?\n' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $idx = [Array]::IndexOf($lines, $repo)
    if ($idx -lt 0 -or $idx + 1 -ge $lines.Count) { throw "Missing plugin source: $repo" }
    $revision = $lines[$idx+1]
    if ($revision -match '(?:^|-g)([0-9a-f]{7,40})$' -and $expected.StartsWith($Matches[1])) { return }
    # git describe can return an exact tag instead of a commit abbreviation.
    if ($revision -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]*$') { throw "Invalid SDK plugin revision: $revision" }
    $tag = "refs/tags/$revision"
    $refs = @(git ls-remote "https://github.com/$repo.git" $tag "$tag^{}")
    if ($LASTEXITCODE -ne 0) { throw "Could not resolve SDK tag $repo/$revision" }
    $peeled = @($refs | Where-Object { $_ -match '\^\{\}$' })
    $actual = if ($peeled.Count -eq 1) { ($peeled[0] -split '\s+')[0] }
              elseif ($refs.Count -eq 1) { ($refs[0] -split '\s+')[0] }
              else { '' }
    if ($actual -ne $expected) { throw "SDK plugin revision mismatch: $repo $revision expected $expected" }
}
if ($manifest.lua_repository -ne 'amzxyz/librime-evo-lua' -or
    $manifest.octagram_repository -ne 'amzxyz/librime-evo-octagram') { throw 'Unexpected plugin sources' }
foreach ($asset in $manifest.assets) {
    $arch = [string]$asset.arch
    $expectedName = "rime-$($manifest.commit.Substring(0,7))-Windows-msvc-$arch.7z"
    if ($asset.name -ne $expectedName -or $asset.sha256 -notmatch '^[a-f0-9]{64}$') {
        throw "Invalid SDK asset for $arch"
    }
    $archive = Join-Path $cache $expectedName
    if (-not (Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $asset.sha256) {
        throw "Missing or invalid resolved EVO SDK archive: $expectedName"
    }
    $extract = Join-Path $cache $arch
    if (Test-Path -LiteralPath $extract) { Remove-Item -LiteralPath $extract -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $extract | Out-Null
    & 7z x $archive "-o$extract" -y
    if ($LASTEXITCODE -ne 0) { throw "Cannot extract SDK: $arch" }
    $versionPath = Join-Path $extract 'version-info.txt'
    if (-not (Test-Path -LiteralPath $versionPath -PathType Leaf)) { throw "SDK $arch has no version information" }
    $info = Get-Content -LiteralPath $versionPath -Raw
    if ($info -notmatch [regex]::Escape($manifest.commit.Substring(0,7)) -or
        $info -notmatch 'amzxyz/librime-evo-lua' -or $info -notmatch 'amzxyz/librime-evo-octagram') {
        throw "SDK $arch has unexpected engine/plugin provenance"
    }
    if ($null -ne $versionInfo -and $versionInfo -cne $info) { throw 'SDK plugin snapshots differ between architectures' }
    Assert-PluginRevision $info $manifest.lua_repository $manifest.lua_commit
    Assert-PluginRevision $info $manifest.octagram_repository $manifest.octagram_commit
    $versionInfo = $info
    $dist = Join-Path $extract 'dist'
    foreach ($required in @('include/rime_api.h','include/rime_levers_api.h','lib/rime.dll','lib/rime.lib')) {
        if (-not (Test-Path -LiteralPath (Join-Path $dist $required) -PathType Leaf)) {
            throw "SDK $arch is missing $required"
        }
    }
    $sdkHeaders = @(Get-ChildItem -Path (Join-Path $dist 'include/rime*.h') -File)
    foreach ($header in $sdkHeaders) {
        $digest = (Get-FileHash -LiteralPath $header.FullName -Algorithm SHA256).Hash
        if ($headers.ContainsKey($header.Name) -and $headers[$header.Name] -ne $digest) {
            throw "Header mismatch between architectures: $($header.Name)"
        }
        $headers[$header.Name] = $digest
        Copy-Item -LiteralPath $header.FullName -Destination (Join-Path $root 'include') -Force
    }
    $libDir = if ($arch -eq 'x64') { 'lib64' } else { 'lib' }
    $outputDir = if ($arch -eq 'x64') { 'output' } else { 'output/Win32' }
    Copy-Item -LiteralPath (Join-Path $dist 'lib/rime.lib') -Destination (Join-Path $root $libDir) -Force
    Copy-Item -LiteralPath (Join-Path $dist 'lib/rime.dll') -Destination (Join-Path $root $outputDir) -Force
    $receipt.archives[$arch] = $asset.sha256
    $receipt.dlls[$arch] = (Get-FileHash -LiteralPath (Join-Path $root "$outputDir/rime.dll") -Algorithm SHA256).Hash.ToLowerInvariant()
}
$receipt.lua_commit = $manifest.lua_commit
$receipt.octagram_commit = $manifest.octagram_commit
$receipt | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $cache 'receipt.json') -Encoding utf8
Copy-Item -LiteralPath (Join-Path $cache 'receipt.json') -Destination (Join-Path $root 'output/evo-sdk-receipt.json') -Force
$versionInfo | Set-Content -LiteralPath (Join-Path $root 'output/evo-version-info.txt') -Encoding utf8
Write-Host "Prepared resolved EVO SDK $($manifest.commit)"
