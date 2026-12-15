param(
    [Parameter(Mandatory = $true)]
    [ValidateSet("Binaries", "Installer")]
    [string]$Stage,

    [Parameter(Mandatory = $true)]
    [string]$SignedDir,

    [Parameter(Mandatory = $true)]
    [string]$TargetDir,

    [string]$Version = ""
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $SignedDir)) {
    throw "Signed artifact directory not found: $SignedDir"
}

$workDir = Join-Path ([System.IO.Path]::GetTempPath()) ("fastsnip-signed-" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $workDir | Out-Null

function Assert-ValidAuthenticode {
    param([string]$FilePath)
    $sig = Get-AuthenticodeSignature -FilePath $FilePath
    Write-Host ("Authenticode check [{0}]: Status={1}, Subject={2}" -f (Split-Path $FilePath -Leaf), $sig.Status, $sig.SignerCertificate.Subject)
    if ($sig.Status -ne "Valid") {
        throw "Authenticode signature verification failed for $FilePath (Status: $($sig.Status), Message: $($sig.StatusMessage))"
    }
}

try {
    # SignPath may return either raw signed files or a signed .zip archive depending on Artifact Configuration.
    $zips = Get-ChildItem -Path $SignedDir -Filter "*.zip" -File -Recurse
    if ($zips.Count -gt 0) {
        foreach ($z in $zips) {
            Write-Host "Expanding signed archive: $($z.FullName)"
            Expand-Archive -Path $z.FullName -DestinationPath $workDir -Force
        }
    } else {
        Copy-Item -Path (Join-Path $SignedDir "*") -Destination $workDir -Recurse -Force
    }

    if ($Stage -eq "Binaries") {
        foreach ($name in @("FastSnip.exe", "FastSnipShellExt.dll")) {
            $found = Get-ChildItem -Path $workDir -Filter $name -File -Recurse | Select-Object -First 1
            if (-not $found) {
                throw "Signed binary '$name' was not found in SignPath output ($SignedDir)."
            }
            Assert-ValidAuthenticode -FilePath $found.FullName
            $dest = Join-Path $TargetDir $name
            Copy-Item -Path $found.FullName -Destination $dest -Force
            Write-Host "Applied signed binary -> $dest"
        }
    } else {
        $pattern = if ($Version) { "FastSnip-Setup-$Version-x64.exe" } else { "FastSnip-Setup-*-x64.exe" }
        $found = Get-ChildItem -Path $workDir -Filter $pattern -File -Recurse | Select-Object -First 1
        if (-not $found) {
            $found = Get-ChildItem -Path $workDir -Filter "*.exe" -File -Recurse | Select-Object -First 1
        }
        if (-not $found) {
            throw "Signed installer matching '$pattern' was not found in SignPath output ($SignedDir)."
        }
        Assert-ValidAuthenticode -FilePath $found.FullName
        $destName = if ($Version) { "FastSnip-Setup-$Version-x64.exe" } else { $found.Name }
        $dest = Join-Path $TargetDir $destName
        Copy-Item -Path $found.FullName -Destination $dest -Force
        Write-Host "Applied signed installer -> $dest"

        # Recompute SHA256SUMS.txt over the final signed artifacts in TargetDir
        $artifacts = Get-ChildItem -Path $TargetDir -File | Where-Object { $_.Extension -in ".exe", ".zip" } | Sort-Object Name
        $checksumFile = Join-Path $TargetDir "SHA256SUMS.txt"
        $lines = foreach ($art in $artifacts) {
            $hash = (Get-FileHash -Path $art.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
            "$hash  $($art.Name)"
        }
        Set-Content -Path $checksumFile -Value $lines -Encoding ASCII
        Write-Host "Updated signed checksums -> $checksumFile"
        Get-Content $checksumFile
    }
} finally {
    if (Test-Path $workDir) {
        Remove-Item -Recurse -Force $workDir -ErrorAction SilentlyContinue
    }
}
