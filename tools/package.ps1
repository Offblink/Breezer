param(
    [string]$Qt = "C:/Qt/6.8.3/msvc2022_64",
    [string]$Out = "dist"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    cmake --preset windows-msvc-release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    cmake --build --preset windows-msvc-release --target TenderBrowser TenderBrowserTests --parallel 8
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    Copy-Item -Force "build/release/Release/TenderBrowser.exe" "$Out/TenderBrowser.exe"
    if (Test-Path "$Out/TenderBrowser.exe.manifest") { }
    # WebView2LoaderStatic.lib is linked statically; no WebView2Loader.dll needed.
    & "$Qt/bin/windeployqt.exe" --release --no-translations --qmldir "qml" "$Out/TenderBrowser.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Packaged: $root/$Out/TenderBrowser.exe"
} finally {
    Pop-Location
}
