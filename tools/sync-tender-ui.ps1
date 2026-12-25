# Copies the Tender design tokens/components that TenderBrowser reuses and
# verifies the copy is byte-identical to the Tender source (hash-checked copy,
# no cross-repo reference).
#
# qml/Expressive.qml intentionally diverges since M5 (TenderBrowser accent
# extension: 20 Metro accents + derived primary roles). When the local file
# carries the "TenderBrowser accent extension" marker the script preserves it
# and records the local hash in the manifest instead of overwriting it.
param(
    [string]$TenderRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) "..\Tender"),
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot),
    [switch]$Force
)

$ErrorActionPreference = "Stop"

$files = @(
    @{ Src = "qml\Expressive.qml"; Dst = "qml\Expressive.qml" }
)

$marker = "TenderBrowser accent extension"
$manifest = @()
foreach ($entry in $files) {
    $src = Join-Path $TenderRoot $entry.Src
    $dst = Join-Path $ProjectRoot $entry.Dst
    if (-not (Test-Path $src)) { throw "Missing Tender source: $src" }
    $dstDir = Split-Path -Parent $dst
    if (-not (Test-Path $dstDir)) { New-Item -ItemType Directory -Force -Path $dstDir | Out-Null }
    $preserved = $false
    if ((Test-Path $dst) -and -not $Force) {
        $localText = Get-Content -LiteralPath $dst -Raw -Encoding UTF8
        if ($localText -and $localText.Contains($marker)) {
            $preserved = $true
            Write-Host ("preserved {0} (local accent extension; pass -Force to overwrite)" -f $entry.Dst)
        }
    }
    if (-not $preserved) {
        Copy-Item -Force $src $dst
        $srcHash = (Get-FileHash -Algorithm SHA256 $src).Hash
        $dstHash = (Get-FileHash -Algorithm SHA256 $dst).Hash
        if ($srcHash -ne $dstHash) { throw "Hash mismatch after copy: $dst" }
    }
    $dstHash = (Get-FileHash -Algorithm SHA256 $dst).Hash
    $manifest += "$dstHash  $($entry.Dst)"
    Write-Host ("synced {0}  {1}" -f $entry.Dst, $dstHash)
}

$manifestPath = Join-Path $ProjectRoot "qml\tender-ui.sha256"
Set-Content -Path $manifestPath -Value $manifest -Encoding ASCII
Write-Host "manifest: $manifestPath"
