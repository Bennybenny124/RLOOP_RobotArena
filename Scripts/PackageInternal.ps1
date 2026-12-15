# Build an internal, offline-testable Win64 Development package from the current on-disk working tree.
# Requires Windows PowerShell 5.1+, Git LFS, CMake 3.20+, MSVC/Windows SDK, UE 5.6 and tar.exe.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)]
    [ValidatePattern('^v[0-9]+\.[0-9]+\.[0-9]+-internal\.[1-9][0-9]*$')]
    [string]$Version,
    [Parameter(Mandatory=$true)]
    [string]$EngineRoot,
    [string]$ResumeWork = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$Root = Split-Path -Parent $PSScriptRoot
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
    $Tools = @('git', 'tar.exe')
    if (-not $ResumeWork) { $Tools += @('cmake', 'ctest') }
    foreach ($tool in $Tools) {
        Get-Command $tool -ErrorAction Stop | Out-Null
    }
    if (Get-Process -Name UnrealEditor -ErrorAction SilentlyContinue) {
        throw 'Close Unreal Editor before packaging.'
    }
    # HEAD is a reference only; local modifications, staged and untracked files are allowed.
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
    if ($ResumeWork) {
        $Work = (Resolve-Path -LiteralPath $ResumeWork).Path
        $Name = Split-Path -Leaf $Work
        $Prefix = "RLOOP-$Version-Win64-Development-"
        if (-not $Name.StartsWith($Prefix) -or $Name.Substring($Prefix.Length) -notmatch '^[0-9a-f]{12}$') {
            throw 'ResumeWork must be the original candidate directory matching Version.'
        }
        $Commit = (git rev-parse --verify ($Name.Substring($Prefix.Length) + '^{commit}')).Trim()
        if ($LASTEXITCODE -ne 0 -or $Commit -notmatch '^[0-9a-f]{40}$') { throw 'Cannot resolve original build reference.' }
        Require-File (Join-Path $Work 'headless-tests.log')
        if (Test-Path -LiteralPath (Join-Path $Work "$Name.zip")) { throw 'ZIP already exists; preserve it. Resume only an unfinished candidate.' }
        $Archive = Join-Path $Work 'archive'
        if (-not (Test-Path -LiteralPath $Archive -PathType Container)) { throw 'Original archive is missing.' }
        Write-Host 'Resuming existing successful UAT archive; no compilation or cooking.'
    } else {
        if (Test-Path -LiteralPath $Work) { throw "Output already exists: $Work. Preserve it or choose a new internal version." }
        New-Item -ItemType Directory -Path $Work -Force | Out-Null
        $Archive = Join-Path $Work 'archive'
        New-Item -ItemType Directory -Path $Archive | Out-Null
    }

    # Do not pull or checkout LFS objects automatically: preserve local inputs.
    if (-not $ResumeWork) { & (Join-Path $PSScriptRoot 'SetupOnnxRuntime.ps1') }
    $OrtRelative = 'ThirdParty/ONNXRuntime/1.22.0'
    $OrtFiles = @("$OrtRelative/bin/RloopOnnxRuntime.dll", "$OrtRelative/notices/LICENSE", "$OrtRelative/notices/ThirdPartyNotices.txt")
    $Shared = "$OrtRelative/bin/onnxruntime_providers_shared.dll"
    if (Test-Path -LiteralPath (Join-Path $Root $Shared)) { $OrtFiles += $Shared }
    foreach ($rel in $OrtFiles) { Require-File (Join-Path $Root $rel) }

    # For resume, validate the archived model pairs rather than today's working tree.
    $ModelSource = $Root
    if ($ResumeWork) {
        $Existing = @(Get-Item -LiteralPath $Archive; Get-ChildItem -LiteralPath $Archive -Directory)
        $Existing = @($Existing | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'RLOOP_RobotArena.exe') -PathType Leaf })
        if ($Existing.Count -ne 1) { throw 'Expected exactly one existing archived Windows bootstrap EXE.' }
        $ModelSource = Join-Path $Existing[0].FullName 'RLOOP_RobotArena'
    }
    $ModelRoot = Join-Path $ModelSource 'Models'
    $ModelFiles = @()
    if (Test-Path -LiteralPath $ModelRoot -PathType Container) {
        $ModelFiles = @(Get-ChildItem -LiteralPath $ModelRoot -Recurse -File |
            Where-Object { $_.Extension -cin @('.onnx','.json') } |
            ForEach-Object { $_.FullName.Substring($ModelSource.Length + 1).Replace('\','/') } |
            Sort-Object)
    }
    $OnnxFiles = @($ModelFiles | Where-Object { $_ -match '\.onnx$' })
    if ($ModelFiles.Count -ne (2 * $OnnxFiles.Count)) { throw 'Expected complete local model pairs.' }
    $Models = @()
    foreach ($rel in $OnnxFiles) {
        if ($rel -notmatch '^Models/([a-z]+_vs_[a-z]+)/(\1_v[1-9][0-9]*)\.onnx$') { throw "Invalid model path: $rel" }
        $Matchup = $Matches[1]
        $Id = $Matches[2]
        $JsonRel = $rel -replace '\.onnx$', '.json'
        if ($JsonRel -notin $ModelFiles) { throw "Missing report: $JsonRel" }
        $Onnx = Join-Path $ModelSource $rel
        $Json = Join-Path $ModelSource $JsonRel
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

    if (-not $ResumeWork) {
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
    }
    $Candidates = @(Get-Item -LiteralPath $Archive; Get-ChildItem -LiteralPath $Archive -Directory)
    $Packages = @($Candidates | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'RLOOP_RobotArena.exe') -PathType Leaf })
    if ($Packages.Count -ne 1) { throw 'Expected exactly one archived Windows bootstrap EXE.' }
    $Package = $Packages[0].FullName
    $StagedProject = Join-Path $Package 'RLOOP_RobotArena'
    Require-File (Join-Path $StagedProject 'Binaries/Win64/RLOOP_RobotArena.exe')
    # UE versions may stage the Visual C++ redistributable instead of the legacy bundle.
    $RedistRelative = 'Engine/Extras/Redist/en-us'
    $Redist = Join-Path $Package $RedistRelative
    $KnownInstallers = @('UEPrereqSetup_x64.exe','UE5PrereqSetup_x64.exe','vc_redist.x64.exe')
    $Prereqs = @($KnownInstallers | Where-Object { Test-Path -LiteralPath (Join-Path $Redist $_) -PathType Leaf })
    if ($Prereqs.Count -eq 0) {
        $EngineRedist = Join-Path $EngineRoot $RedistRelative
        $Available = @($KnownInstallers | Where-Object { Test-Path -LiteralPath (Join-Path $EngineRedist $_) -PathType Leaf })
        if ($Available.Count -gt 0) {
            New-Item -ItemType Directory -Path $Redist -Force | Out-Null
            foreach ($Installer in $Available) {
                Copy-Item -LiteralPath (Join-Path $EngineRedist $Installer) -Destination $Redist
            }
            $Prereqs = $Available
        } else {
            Write-Warning 'No recognized prerequisite installer found. Clean-machine test required; install official Microsoft x64 VC++ redistributable if needed.'
        }
    }
    Write-Host ("Prerequisite installers: " + ($Prereqs -join ', '))
    $Paks = @(Get-ChildItem -LiteralPath (Join-Path $StagedProject 'Content/Paks') -File)
    if (@($Paks | Where-Object { $_.Extension -in @('.pak','.utoc') }).Count -eq 0) { throw 'No cooked package containers.' }
    foreach ($rel in ($ModelFiles + $OrtFiles)) {
        $Staged = Join-Path $StagedProject $rel
        Require-File $Staged
        $SourceRoot = $Root
        if ($rel.StartsWith('Models/')) { $SourceRoot = $ModelSource }
        if ((Hash $Staged) -ne (Hash (Join-Path $SourceRoot $rel))) { throw "Staged bytes differ: $rel" }
    }
    $StagedModelRoot = Join-Path $StagedProject 'Models'
    $ActualModels = @()
    if (Test-Path -LiteralPath $StagedModelRoot -PathType Container) {
        $ActualModels = @(Get-ChildItem -LiteralPath $StagedModelRoot -File -Recurse |
            Where-Object { $_.Extension -cin @('.onnx','.json') })
    }
    if ($ActualModels.Count -ne $ModelFiles.Count) { throw 'Unexpected/stale staged models; inspect the staging directory.' }
    $Manifest = [ordered]@{
        version=$Version; commit=$Commit; platform='Win64'; configuration='Development'
        engine=$EngineVersion; native_ort='1.22.0'; startup_map='/Game/Arena'
        finalized_utc=[DateTime]::UtcNow.ToString('o'); models=$Models
        resumed_archive=[bool]$ResumeWork; prerequisite_installers=$Prereqs
        headless_tests=$(if ($ResumeWork) { 'prior test log present; owner confirms successful original build' } else { 'passed (enabled CTest tests only)' })
        source_provenance='working_tree'; reproducible_from_commit=$false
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
