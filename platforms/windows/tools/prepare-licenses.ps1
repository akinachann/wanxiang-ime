# Install notices for the exact engine archive and the upstream GPL frontend.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$manifest = Get-Content (Join-Path $root 'output/evo-sdk-receipt.json') -Raw | ConvertFrom-Json
$dir = Join-Path $root 'output/licenses'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
function Get-License([string]$repo,[string]$revision,[string]$name) {
    if ($repo -notmatch '^[\w.-]+/[\w.-]+$' -or $revision -notmatch '^[\w.-]+$') { throw 'Invalid license source' }
    $uri = "https://raw.githubusercontent.com/$repo/$revision/LICENSE"
    Invoke-WebRequest -Uri $uri -OutFile (Join-Path $dir $name)
}
Get-License $manifest.repository $manifest.engine_commit 'librime-evo-LICENSE.txt'
# The upstream batch script writes "echo %plugin% >> version-info.txt".
# cmd.exe preserves whitespace before the redirection operator.
[string[]]$lines = @(Get-Content -LiteralPath (Join-Path $root 'output/evo-version-info.txt') -Encoding utf8 |
    ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
foreach ($repo in @('amzxyz/librime-evo-lua','amzxyz/librime-evo-octagram','rime/librime-predict')) {
    $idx = [Array]::IndexOf($lines,$repo)
    if ($idx -lt 0) {
        if ($repo -eq 'rime/librime-predict') { continue }
        throw "Missing plugin provenance: $repo"
    }
    if ($idx + 1 -ge $lines.Count) { throw "Missing plugin revision: $repo" }
    $revision = $lines[$idx+1].Trim()
    if ($revision -match '-g([0-9a-f]{7,40})$') { $revision = $Matches[1] }
    Get-License $repo $revision (($repo -split '/')[1] + '-LICENSE.txt')
}
Copy-Item (Join-Path $env:BOOST_ROOT 'LICENSE_1_0.txt') (Join-Path $dir 'Boost-LICENSE.txt') -Force
Copy-Item (Join-Path $root 'LICENSE.txt') (Join-Path $dir 'Weasel-GPL-3.0.txt') -Force
@'
Wanxiang Pinyin for Windows is based on Weasel (GPL-3.0).
Source and build instructions: https://github.com/amzxyz/wanxiang-ime
Original frontend: https://github.com/rime/weasel
Engine and plugin sources: see ../evo-version-info.txt and ../evo-sdk-receipt.json.
EVO source tree also records its dependency submodules and their licenses.
'@ | Set-Content (Join-Path $dir 'SOURCES.txt') -Encoding utf8
