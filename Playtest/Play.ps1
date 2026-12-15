# Launch the owner-approved package using the repository's independently maintained models.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$Root = Split-Path -Parent $PSScriptRoot
function Hash([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function RequireFile([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing file: $Path. Pull the latest Git and Git LFS files." }
}
$Mutex = New-Object System.Threading.Mutex($false, 'Local\RLOOP_Playtest_Launch')
$Locked = $false
try {
    try { $Locked = $Mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $Locked = $true }
    if (-not $Locked) { throw 'Another playtest launcher is active.' }
    if (Get-Process -Name RLOOP_RobotArena,RLOOP_RobotArena-Win64-Development -ErrorAction SilentlyContinue) {
        throw 'Close the running game before updating models or launching again.'
    }
    $MetaPath = Join-Path $PSScriptRoot 'Latest/VERSION.json'
    $Zip = Join-Path $PSScriptRoot 'Latest/Game.zip'
    RequireFile $MetaPath
    RequireFile $Zip
    $Meta = Get-Content -LiteralPath $MetaPath -Raw | ConvertFrom-Json
    if ($Meta.version -notmatch '^v[0-9]+\.[0-9]+\.[0-9]+-internal\.[1-9][0-9]*$' -or
        $Meta.commit -notmatch '^[0-9a-f]{40}$' -or $Meta.sha256 -notmatch '^[0-9a-f]{64}$' -or
        $Meta.platform -ne 'Win64' -or $Meta.configuration -ne 'Development') { throw 'Invalid playtest metadata.' }
    if ((Get-Item -LiteralPath $Zip).Length -ne $Meta.bytes) {
        throw 'Game.zip is incomplete or an LFS pointer. Run git lfs pull.'
    }
    $Cache = Join-Path $PSScriptRoot '.cache'
    $Package = Join-Path $Cache "$($Meta.version)-$($Meta.sha256)"
    if (-not (Test-Path -LiteralPath $Package)) {
        if ((Hash $Zip) -ne $Meta.sha256) { throw 'Package checksum mismatch. Run git lfs pull and retry.' }
        New-Item -ItemType Directory -Path $Cache -Force | Out-Null
        $Temp = Join-Path $Cache ("extract-" + [Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $Temp | Out-Null
        try {
            & tar.exe -xf $Zip -C $Temp
            if ($LASTEXITCODE -ne 0) { throw 'ZIP extraction failed.' }
            RequireFile (Join-Path $Temp 'RLOOP_RobotArena.exe')
            $Info = Get-Content -LiteralPath (Join-Path $Temp 'BUILD_INFO.json') -Raw | ConvertFrom-Json
            if ($Info.version -ne $Meta.version -or $Info.commit -ne $Meta.commit) { throw 'Package identity mismatch.' }
            Move-Item -LiteralPath $Temp -Destination $Package
        } finally {
            if (Test-Path -LiteralPath $Temp) { Remove-Item -LiteralPath $Temp -Recurse -Force }
        }
    }
    $Exe = Join-Path $Package 'RLOOP_RobotArena.exe'
    RequireFile $Exe
    $Project = Join-Path $Package 'RLOOP_RobotArena'
    $Source = Join-Path $Root 'Models'
    $Target = Join-Path $Project 'Models'
    $Next = Join-Path $Project ("Models-sync-" + [Guid]::NewGuid().ToString('N'))
    $Backup = "$Next-backup"
    if (-not (Test-Path -LiteralPath $Source -PathType Container)) { throw 'Repository Models directory is missing.' }
    New-Item -ItemType Directory -Path $Next | Out-Null
    try {
        $Pairs = @(Get-ChildItem -LiteralPath $Source -Directory | Where-Object { $_.Name -match '^[a-z]+_vs_[a-z]+$' })
        $Count = 0
        foreach ($Pair in $Pairs) {
            $Files = @(Get-ChildItem -LiteralPath $Pair.FullName -File | Where-Object { $_.Extension -in @('.onnx','.json') })
            $Onnx = @($Files | Where-Object { $_.Extension -eq '.onnx' })
            if ($Files.Count -ne 2 * $Onnx.Count) { throw "Incomplete model pair in $($Pair.Name)." }
            foreach ($Model in $Onnx) {
                if ($Model.BaseName -notmatch ('^' + [regex]::Escape($Pair.Name) + '_v[1-9][0-9]*$')) { throw "Invalid model ID: $($Model.Name)" }
                $Json = Join-Path $Pair.FullName ($Model.BaseName + '.json')
                RequireFile $Json
                $Report = Get-Content -LiteralPath $Json -Raw | ConvertFrom-Json
                if ($Report.model_id -ne $Model.BaseName -or $Report.matchup -ne $Pair.Name -or
                    $Report.onnx_bytes -ne $Model.Length -or $Report.onnx_sha256 -ne (Hash $Model.FullName)) {
                    throw "Invalid model or LFS pointer: $($Model.FullName)"
                }
                $Dest = Join-Path $Next $Pair.Name
                New-Item -ItemType Directory -Path $Dest -Force | Out-Null
                Copy-Item -LiteralPath $Model.FullName,$Json -Destination $Dest
                if ((Hash (Join-Path $Dest $Model.Name)) -ne $Report.onnx_sha256 -or
                    (Hash (Join-Path $Dest ($Model.BaseName + '.json'))) -ne (Hash $Json)) { throw 'Model changed during sync.' }
                $Count++
            }
        }
        if (Test-Path -LiteralPath $Target) { Move-Item -LiteralPath $Target -Destination $Backup }
        try { Move-Item -LiteralPath $Next -Destination $Target }
        catch {
            if (Test-Path -LiteralPath $Backup) { Move-Item -LiteralPath $Backup -Destination $Target }
            throw
        }
        if (Test-Path -LiteralPath $Backup) { Remove-Item -LiteralPath $Backup -Recurse -Force }
        Write-Host "Synced $Count model pairs from repository Models."
    } finally {
        if (Test-Path -LiteralPath $Next) { Remove-Item -LiteralPath $Next -Recurse -Force }
    }
    Write-Host "Launching $($Meta.version) / $($Meta.commit) (DX11)"
    Start-Process -FilePath $Exe -WorkingDirectory $Package -ArgumentList @('-dx11')
} catch {
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 1
} finally {
    if ($Locked) { $Mutex.ReleaseMutex() }
    $Mutex.Dispose()
}
