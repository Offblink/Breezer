# Copies the Tender design tokens/components that TenderBrowser reuses and
# verifies the copy is byte-identical to the Tender source (hash-checked copy,
# no cross-repo reference).
param(
    [string]$TenderRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) "..\Tender"),
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = "Stop"

$files = @(
    @{ Src = "qml\Expressive.qml"; Dst = "qml\Expressive.qml" }
)

$manifest = @()
foreach ($entry in $files) {
    $src = Join-Path $TenderRoot $entry.Src
    $dst = Join-Path $ProjectRoot $entry.Dst
    if (-not (Test-Path $src)) { throw "Missing Tender source: $src" }
    $dstDir = Split-Path -Parent $dst
    if (-not (Test-Path $dstDir)) { New-Item -ItemType Directory -Force -Path $dstDir | Out-Null }
    Copy-Item -Force $src $dst
    $srcHash = (Get-FileHash -Algorithm SHA256 $src).Hash
    $dstHash = (Get-FileHash -Algorithm SHA256 $dst).Hash
    if ($srcHash -ne $dstHash) { throw "Hash mismatch after copy: $dst" }
    $manifest += "$dstHash  $($entry.Dst)"
    Write-Host ("synced {0}  {1}" -f $entry.Dst, $srcHash)
}

$manifestPath = Join-Path $ProjectRoot "qml\tender-ui.sha256"
Set-Content -Path $manifestPath -Value $manifest -Encoding ASCII
Write-Host "manifest: $manifestPath"
