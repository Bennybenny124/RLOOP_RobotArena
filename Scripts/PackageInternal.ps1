# Build an internal, offline-testable Win64 Development package from a committed checkout plus explicitly allowed local content.
# Requires Windows PowerShell 5.1+, Git LFS, CMake 3.20+, MSVC/Windows SDK, UE 5.6 and tar.exe.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)]
    [ValidatePattern('^v[0-9]+\.[0-9]+\.[0-9]+-internal\.[1-9][0-9]*$')]
    [string]$Version,
    [Parameter(Mandatory=$true)]
    [string]$EngineRoot,
    [string]$LocalAssetPaths = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$Root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'LocalAssetInputs.ps1')
function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE" }
}
function Require-File([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing file: $Path" }
}
function Hash([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
Push-Location $Root
try {
    if ($env:OS -ne 'Windows_NT' -or -not [Environment]::Is64BitOperatingSystem) {
        throw 'Win64 packaging requires 64-bit Windows.'
    }
    foreach ($tool in @('git', 'cmake', 'ctest', 'tar.exe')) {
        Get-Command $tool -ErrorAction Stop | Out-Null
    }
    if (Get-Process -Name UnrealEditor -ErrorAction SilentlyContinue) {
        throw 'Close Unreal Editor before packaging.'
    }
    $LocalInputs = Get-LocalAssetSnapshot -RepositoryRoot $Root -LocalAssetPaths $LocalAssetPaths
    $InputSignature = $LocalInputs | ConvertTo-Json -Depth 8 -Compress
    if ($LocalInputs.paths.Count -gt 0) { Write-Warning 'Local content build: Git commit alone cannot reproduce these assets.' }
    $Commit = (git rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $Commit -notmatch '^[0-9a-f]{40}$') { throw 'Cannot identify Git commit.' }
    $EngineRoot = (Resolve-Path -LiteralPath $EngineRoot).Path
    $Uat = Join-Path $EngineRoot 'Engine/Build/BatchFiles/RunUAT.bat'
    $EngineVersionPath = Join-Path $EngineRoot 'Engine/Build/Build.version'
    Require-File $Uat
    Require-File $EngineVersionPath
    $EngineVersion = Get-Content -LiteralPath $EngineVersionPath -Raw | ConvertFrom-Json
    if ($EngineVersion.MajorVersion -ne 5 -or $EngineVersion.MinorVersion -ne 6) { throw 'UE 5.6 required.' }
    $Project = Join-Path $Root 'RLOOP_RobotArena.uproject'
    Require-File $Project
    Require-File (Join-Path $Root 'Content/Arena.umap')
    $Name = "RLOOP-$Version-Win64-Development-$($Commit.Substring(0,12))"
    $Work = Join-Path $Root "Saved/Packages/$Name"
    if (Test-Path -LiteralPath $Work) { throw "Output already exists: $Work. Preserve it or choose a new internal version." }
    New-Item -ItemType Directory -Path $Work -Force | Out-Null
    $Archive = Join-Path $Work 'archive'
    New-Item -ItemType Directory -Path $Archive | Out-Null

    Invoke-Checked git @('lfs','pull')
    & (Join-Path $PSScriptRoot 'SetupOnnxRuntime.ps1')
    $OrtRelative = 'ThirdParty/ONNXRuntime/1.22.0'
    $OrtFiles = @("$OrtRelative/bin/RloopOnnxRuntime.dll", "$OrtRelative/notices/LICENSE", "$OrtRelative/notices/ThirdPartyNotices.txt")
    $Shared = "$OrtRelative/bin/onnxruntime_providers_shared.dll"
    if (Test-Path -LiteralPath (Join-Path $Root $Shared)) { $OrtFiles += $Shared }
    foreach ($rel in $OrtFiles) { Require-File (Join-Path $Root $rel) }

    # Use the tracked release inventory, not a stale local catalog or arbitrary files.
    $TrackedModels = @(git ls-files -- Models | Where-Object { $_ -match '\.(onnx|json)$' })
    if ($LASTEXITCODE -ne 0) { throw 'Cannot list tracked models.' }
    $OnnxFiles = @($TrackedModels | Where-Object { $_ -match '\.onnx$' })
    if ($OnnxFiles.Count -eq 0 -or $TrackedModels.Count -ne (2 * $OnnxFiles.Count)) { throw 'Expected complete model pairs.' }
    $Models = @()
    foreach ($rel in $OnnxFiles) {
        if ($rel -notmatch '^Models/([a-z]+_vs_[a-z]+)/(\1_v[1-9][0-9]*)\.onnx$') { throw "Invalid model path: $rel" }
        $Matchup = $Matches[1]
        $Id = $Matches[2]
        $JsonRel = $rel -replace '\.onnx$', '.json'
        if ($JsonRel -notin $TrackedModels) { throw "Untracked or missing report: $JsonRel" }
        $Onnx = Join-Path $Root $rel
        $Json = Join-Path $Root $JsonRel
        Require-File $Onnx
        Require-File $Json
        $Report = Get-Content -LiteralPath $Json -Raw | ConvertFrom-Json
        $Sha = Hash $Onnx
        if ($Report.model_id -ne $Id -or $Report.matchup -ne $Matchup -or
            $Report.onnx_bytes -ne (Get-Item -LiteralPath $Onnx).Length -or $Report.onnx_sha256 -ne $Sha) {
            throw "Model report/bytes/hash mismatch (possible LFS pointer): $rel"
        }
        $Models += [ordered]@{ model_id=$Id; matchup=$Matchup; onnx=$rel; bytes=$Report.onnx_bytes; sha256=$Sha; report=$JsonRel; report_sha256=(Hash $Json) }
    }
    $AfterSetup = Get-LocalAssetSnapshot -RepositoryRoot $Root -LocalAssetPaths $LocalAssetPaths
    if (($AfterSetup | ConvertTo-Json -Depth 8 -Compress) -cne $InputSignature) { throw 'Dependency setup changed the checkout or local assets; abort.' }

    # Keep build caches outside version-specific outputs; never skip tests.
    $Core = Join-Path $Root 'Saved/PackagingCore'
    Invoke-Checked cmake @('-S', $Root, '-B', $Core, '-DCMAKE_BUILD_TYPE=Debug', '-DBUILD_TESTING=ON', '-DRLOOP_BUILD_PYTHON=OFF')
    Invoke-Checked cmake @('--build', $Core, '--config', 'Debug', '--parallel')
    Invoke-Checked ctest @('--test-dir', $Core, '-C', 'Debug', '--output-on-failure', '--no-tests=error')
    Copy-Item -LiteralPath (Join-Path $Core 'Testing/Temporary/LastTest.log') -Destination (Join-Path $Work 'headless-tests.log')

    # Keep local UE caches; use a new archive directory on every build.
    Invoke-Checked $Uat @('BuildCookRun', "-project=$Project", '-platform=Win64', '-clientconfig=Development',
        '-noP4', '-unattended', '-utf8output', '-build', '-cook', '-map=/Game/Arena',
        '-stage', '-pak', '-prereqs', '-nodebuginfo', '-archive', "-archivedirectory=$Archive")
    $Candidates = @(Get-Item -LiteralPath $Archive; Get-ChildItem -LiteralPath $Archive -Directory)
    $Packages = @($Candidates | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'RLOOP_RobotArena.exe') -PathType Leaf })
    if ($Packages.Count -ne 1) { throw 'Expected exactly one archived Windows bootstrap EXE.' }
    $Package = $Packages[0].FullName
    $StagedProject = Join-Path $Package 'RLOOP_RobotArena'
    Require-File (Join-Path $StagedProject 'Binaries/Win64/RLOOP_RobotArena.exe')
    Require-File (Join-Path $Package 'Engine/Extras/Redist/en-us/UEPrereqSetup_x64.exe')
    $Paks = @(Get-ChildItem -LiteralPath (Join-Path $StagedProject 'Content/Paks') -File)
    if (@($Paks | Where-Object { $_.Extension -in @('.pak','.utoc') }).Count -eq 0) { throw 'No cooked package containers.' }
    foreach ($rel in ($TrackedModels + $OrtFiles)) {
        $Staged = Join-Path $StagedProject $rel
        Require-File $Staged
        if ((Hash $Staged) -ne (Hash (Join-Path $Root $rel))) { throw "Staged bytes differ: $rel" }
    }
    $StagedModelRoot = Join-Path $StagedProject 'Models'
    $ActualModels = @(Get-ChildItem -LiteralPath $StagedModelRoot -File -Recurse |
        Where-Object { $_.Extension -in @('.onnx','.json') })
    if ($ActualModels.Count -ne $TrackedModels.Count) { throw 'Unexpected/stale staged models; inspect the staging directory.' }
    $AfterBuild = Get-LocalAssetSnapshot -RepositoryRoot $Root -LocalAssetPaths $LocalAssetPaths
    $FinalCommit = (git rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or ($AfterBuild | ConvertTo-Json -Depth 8 -Compress) -cne $InputSignature -or $FinalCommit -ne $Commit) {
        throw 'Checkout changed during build; discard this candidate.'
    }
    $Manifest = [ordered]@{
        version=$Version; commit=$Commit; platform='Win64'; configuration='Development'
        engine=$EngineVersion; native_ort='1.22.0'; startup_map='/Game/Arena'
        built_utc=[DateTime]::UtcNow.ToString('o'); models=$Models
        headless_tests='passed (enabled CTest tests only)'
        source_provenance=$(if ($LocalInputs.paths.Count -gt 0) { 'commit_plus_local_content' } else { 'commit' })
        local_content=$LocalInputs
        standalone_smoke='pending'; distribution='playtest candidate; manual approval required'
    }
    $Manifest | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $Package 'BUILD_INFO.json') -Encoding UTF8
    Copy-Item -LiteralPath (Join-Path $Package 'BUILD_INFO.json') -Destination (Join-Path $Work 'BUILD_INFO.json')
    $Zip = Join-Path $Work "$Name.zip"
    # Windows bsdtar supports ZIP64; avoid Compress-Archive's size/hidden-file limitations.
    Invoke-Checked 'tar.exe' @('-a', '-cf', $Zip, '-C', $Package, '.')
    Invoke-Checked 'tar.exe' @('-tf', $Zip) | Out-Null
    "$(Hash $Zip)  $Name.zip" | Set-Content -LiteralPath "$Zip.sha256" -Encoding ASCII
    Write-Host "Candidate (NOT smoke-tested or approved): $Zip"
    Write-Host "SHA-256: $Zip.sha256"
    Write-Host 'Complete docs/internal-packaging.md checklist before promoting the package.'
} finally {
    Pop-Location
}
