# Explicit owner approval only; prepare Git changes, never commit or push automatically.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$CandidateZip,
    [switch]$Approved
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (-not $Approved) { throw 'Review smoke results and public redistribution rights, then explicitly pass -Approved.' }
$Root = Split-Path -Parent $PSScriptRoot
$Zip = (Resolve-Path -LiteralPath $CandidateZip).Path
if ([IO.Path]::GetExtension($Zip) -ne '.zip') { throw 'Choose a candidate ZIP.' }
$Info = Get-Content -LiteralPath (Join-Path (Split-Path -Parent $Zip) 'BUILD_INFO.json') -Raw | ConvertFrom-Json
$Digest = (Get-FileHash -LiteralPath $Zip -Algorithm SHA256).Hash.ToLowerInvariant()
$Expected = (Get-Content -LiteralPath "$Zip.sha256" -Raw).Trim()
if ($Expected -ne "$Digest  $([IO.Path]::GetFileName($Zip))") { throw 'Candidate checksum mismatch.' }
$Bytes = (Get-Item -LiteralPath $Zip).Length
if ($Bytes -ge 2000000000) { throw 'ZIP exceeds conservative GitHub Free LFS per-file limit (2 GB). Do not publish; split the package design or use another distribution method.' }
if ($Info.version -notmatch '^v[0-9]+\.[0-9]+\.[0-9]+-internal\.[1-9][0-9]*$' -or
    $Info.commit -notmatch '^[0-9a-f]{40}$' -or $Info.platform -ne 'Win64' -or $Info.configuration -ne 'Development') { throw 'Invalid candidate identity.' }
Push-Location $Root
try {
    & git lfs version
    if ($LASTEXITCODE -ne 0) { throw 'Git LFS is required.' }
    $Attr = git check-attr filter -- Playtest/Latest/Game.zip
    if ($LASTEXITCODE -ne 0 -or $Attr -notmatch ': filter: lfs$') { throw 'Game.zip must be tracked by Git LFS.' }
    $Latest = Join-Path $Root 'Playtest/Latest'
    $OldMeta = Join-Path $Latest 'VERSION.json'
    if (Test-Path -LiteralPath $OldMeta) {
        $Previous = Get-Content -LiteralPath $OldMeta -Raw | ConvertFrom-Json
        $OldParts = $Previous.version -split '-internal\.'
        $NewParts = $Info.version -split '-internal\.'
        $OldVersion = [version]($OldParts[0].Substring(1))
        $NewVersion = [version]($NewParts[0].Substring(1))
        if ($NewVersion -lt $OldVersion -or ($NewVersion -eq $OldVersion -and [long]$NewParts[1] -le [long]$OldParts[1])) {
            throw 'Choose a newer version; never replace an already published version ID.'
        }
    }
    $Temp = Join-Path $Root ("Playtest/.publish-" + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $Temp | Out-Null
    try {
        $New = Join-Path $Temp 'new'
        New-Item -ItemType Directory -Path $New | Out-Null
        Copy-Item -LiteralPath $Zip -Destination (Join-Path $New 'Game.zip')
        if ((Get-FileHash -LiteralPath (Join-Path $New 'Game.zip') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Digest) { throw 'Copy checksum mismatch.' }
        [ordered]@{
            version=$Info.version; commit=$Info.commit; platform=$Info.platform
            configuration=$Info.configuration; sha256=$Digest; bytes=$Bytes
            source_provenance='working_tree'; reproducible_from_commit=$false
            approved_utc=[DateTime]::UtcNow.ToString('o')
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $New 'VERSION.json') -Encoding UTF8
        $Backup = Join-Path $Temp 'previous'
        if (Test-Path -LiteralPath $Latest) { Move-Item -LiteralPath $Latest -Destination $Backup }
        try { Move-Item -LiteralPath $New -Destination $Latest }
        catch {
            if (Test-Path -LiteralPath $Backup) { Move-Item -LiteralPath $Backup -Destination $Latest }
            throw
        }
        Write-Host "Prepared $($Info.version). Review and commit BOTH Latest files together; no Git push was performed."
        Write-Host 'git add -- Playtest/Latest/Game.zip Playtest/Latest/VERSION.json'
        Write-Host 'git lfs status'
        Write-Host ('git commit --only -m "build(infra): publish playtest ' + $Info.version + '" -- Playtest/Latest/Game.zip Playtest/Latest/VERSION.json')
    } finally {
        if ((Test-Path -LiteralPath $Latest) -and (Test-Path -LiteralPath $Temp)) { Remove-Item -LiteralPath $Temp -Recurse -Force }
    }
} finally { Pop-Location }
