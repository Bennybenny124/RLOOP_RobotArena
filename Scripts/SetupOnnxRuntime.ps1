# Install the official, pinned Win64 CPU SDK for UE builds, not game players.
# Run from any directory. Does not install Python or modify UE.
$ErrorActionPreference = "Stop"
$Version = "1.22.0"
$Root = Split-Path -Parent $PSScriptRoot
$Dest = Join-Path $Root "ThirdParty/ONNXRuntime/$Version"
$Header = Join-Path $Dest "include/onnxruntime_c_api.h"
$Dll = Join-Path $Dest "bin/RloopOnnxRuntime.dll"
if ((Test-Path $Header) -and (Test-Path $Dll) -and (Test-Path (Join-Path $Dest "notices/ThirdPartyNotices.txt"))) {
    Write-Host "ONNX Runtime $Version already installed: $Dest"
    return
}
$Work = Join-Path ([System.IO.Path]::GetTempPath()) ("rloop-ort-" + [Guid]::NewGuid().ToString("N"))
$Archive = "onnxruntime-win-x64-$Version.zip"
$Zip = Join-Path $Work $Archive
$Extract = Join-Path $Work "extract"
New-Item -ItemType Directory -Force $Work | Out-Null
try {
    $Url = "https://github.com/microsoft/onnxruntime/releases/download/v$Version/$Archive"
    Write-Host "Downloading official CPU SDK: $Url"
    Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $Zip
    $ActualHash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLowerInvariant()
    Write-Host "Archive SHA256: $ActualHash"
    # GitHub exposes digests for some release assets; older releases may omit them.
    $Release = Invoke-RestMethod -Uri "https://api.github.com/repos/microsoft/onnxruntime/releases/tags/v$Version" -Headers @{"User-Agent"="RLOOP-SDK-Setup"}
    $Asset = $Release.assets | Where-Object { $_.name -eq $Archive }
    if (-not $Asset) { throw "Pinned archive not listed by the official release" }
    if ($Asset.digest -and $Asset.digest -ne "sha256:$ActualHash") { throw "SDK archive digest mismatch" }
    if (-not $Asset.digest) { Write-Warning "Official release does not publish an archive digest; downloaded via HTTPS." }
    Expand-Archive -LiteralPath $Zip -DestinationPath $Extract
    $Sdk = Join-Path $Extract "onnxruntime-win-x64-$Version"
    foreach ($Required in @("include/onnxruntime_c_api.h", "lib/onnxruntime.dll", "LICENSE", "ThirdPartyNotices.txt")) {
        if (-not (Test-Path (Join-Path $Sdk $Required))) { throw "SDK missing $Required" }
    }
    New-Item -ItemType Directory -Force (Join-Path $Dest "include"), (Join-Path $Dest "bin"), (Join-Path $Dest "notices") | Out-Null
    Copy-Item (Join-Path $Sdk "include/*") (Join-Path $Dest "include") -Recurse -Force
    Copy-Item (Join-Path $Sdk "lib/onnxruntime.dll") $Dll -Force
    # CPU EP is built into the core DLL. Preserve shared provider support if supplied.
    $Shared = Join-Path $Sdk "lib/onnxruntime_providers_shared.dll"
    if (Test-Path $Shared) { Copy-Item $Shared (Join-Path $Dest "bin") -Force }
    Copy-Item (Join-Path $Sdk "LICENSE"), (Join-Path $Sdk "ThirdPartyNotices.txt") (Join-Path $Dest "notices") -Force
    Write-Host "ONNX Runtime $Version installed: $Dest"
} finally {
    Remove-Item $Work -Recurse -Force
}
