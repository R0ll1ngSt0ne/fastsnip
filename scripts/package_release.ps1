param(
    [string]$Version = "1.6.0",
    [string]$BuildDir = (Join-Path $PSScriptRoot "..\build"),
    [string]$OutputDir = (Join-Path $PSScriptRoot "..\dist"),
    [switch]$RequireInstaller
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$buildPath = (Resolve-Path $BuildDir).Path
$exePath = Join-Path $buildPath "FastSnip.exe"
$shellExtPath = Join-Path $buildPath "FastSnipShellExt.dll"
$pdfiumDllPath = Join-Path $buildPath "pdfium.dll"
$pdfiumLicensePath = Join-Path $buildPath "PDFIUM_LICENSE.txt"

if (-not (Test-Path $exePath)) {
    throw "FastSnip.exe not found at $exePath. Build Release first."
}
if (-not (Test-Path $shellExtPath)) {
    throw "FastSnipShellExt.dll not found at $shellExtPath. Build Release first."
}
if (-not (Test-Path $pdfiumDllPath)) {
    throw "pdfium.dll not found at $pdfiumDllPath. Build Release first."
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$outPath = (Resolve-Path $OutputDir).Path

# 1. Build Portable ZIP
$stageDir = Join-Path $outPath "portable_stage"
if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Copy-Item $exePath -Destination $stageDir
Copy-Item $shellExtPath -Destination $stageDir
Copy-Item $pdfiumDllPath -Destination $stageDir
if (Test-Path $pdfiumLicensePath) {
    Copy-Item $pdfiumLicensePath -Destination $stageDir
}
Copy-Item (Join-Path $repoRoot "README.md") -Destination $stageDir
Copy-Item (Join-Path $repoRoot "LICENSE") -Destination $stageDir

$zipName = "FastSnip-$Version-win64-portable.zip"
$zipPath = Join-Path $outPath $zipName
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -CompressionLevel Optimal
Remove-Item -Recurse -Force $stageDir
Write-Host "Created portable archive: $zipPath"

# 2. Build Inno Setup Installer
$iscc = $null
foreach ($candidate in @(
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)) {
    if (Test-Path $candidate) { $iscc = $candidate; break }
}
if (-not $iscc) {
    $cmd = Get-Command iscc -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
}

if ($iscc) {
    $issPath = Join-Path $repoRoot "installer\FastSnip.iss"
    & $iscc "/DAppVersion=$Version" "/DBuildDir=$buildPath" "/DOutputDir=$outPath" $issPath
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC failed with exit code $LASTEXITCODE"
    }
    Write-Host "Created installer in $outPath"
} elseif ($RequireInstaller) {
    throw "Inno Setup 6 (ISCC.exe) not found, but -RequireInstaller was specified."
} else {
    Write-Warning "Inno Setup 6 (ISCC.exe) not installed locally; skipped .exe installer build."
}

# 3. Generate SHA256SUMS.txt
$artifacts = Get-ChildItem -Path $outPath -File | Where-Object { $_.Extension -in ".exe", ".zip" } | Sort-Object Name
$checksumFile = Join-Path $outPath "SHA256SUMS.txt"
$lines = foreach ($art in $artifacts) {
    $hash = (Get-FileHash -Path $art.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $($art.Name)"
}
Set-Content -Path $checksumFile -Value $lines -Encoding ASCII
Write-Host "Wrote checksums: $checksumFile"
Get-Content $checksumFile
