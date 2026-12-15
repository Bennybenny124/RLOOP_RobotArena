# Shared guard for explicitly permitted local, uncommitted UE content.
# Call from the repository root. Never stages, ignores, stashes or deletes assets.
function Get-LocalAssetSnapshot {
    param([string]$RepositoryRoot, [string]$LocalAssetPaths = '')
    $Paths = @()
    $Inventory = @()
    foreach ($Entry in ($LocalAssetPaths -split ';')) {
        if ([string]::IsNullOrWhiteSpace($Entry)) { continue }
        $Rel = $Entry.Trim().Replace('\','/').TrimEnd('/')
        if ($Rel -notmatch '^Content/[^/]+(?:/[^/]+)*$' -or
            $Rel -match '(^|/)\.{1,2}(/|$)|[:*?"<>|]') {
            throw "Use an explicit repository-relative Content subdirectory or file: $Entry"
        }
        $Full = Join-Path $RepositoryRoot $Rel
        $Item = Get-Item -LiteralPath $Full -Force -ErrorAction Stop
        $Parent = $Item
        while ($null -ne $Parent -and $Parent.FullName -ne $RepositoryRoot) {
            if ($Parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse points not supported: $Rel" }
            if ($Parent -is [IO.FileInfo]) { $Parent = $Parent.Directory } else { $Parent = $Parent.Parent }
        }
        if ($null -eq $Parent) { throw "Path is outside repository: $Rel" }
        $Paths += $Rel
        if ($Item.PSIsContainer) {
            $Children = @(Get-ChildItem -LiteralPath $Full -Recurse -Force)
            if (@($Children | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count -gt 0) {
                throw "Reparse points not supported within $Rel"
            }
            $AssetFiles = @($Children | Where-Object { -not $_.PSIsContainer })
        } else { $AssetFiles = @($Item) }
        foreach ($File in $AssetFiles) {
            $RelativeFile = $File.FullName.Substring($RepositoryRoot.Length + 1).Replace('\','/')
            $Inventory += [ordered]@{
                path=$RelativeFile; bytes=$File.Length
                sha256=(Get-FileHash -LiteralPath $File.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
            }
        }
    }
    $Status = @(git -c core.quotepath=false status --porcelain=v1 --untracked-files=all --no-renames)
    if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect Git status.' }
    foreach ($Line in $Status) {
        if ($Line.Length -lt 4) { throw "Unexpected Git status: $Line" }
        $Kind = $Line.Substring(0,2)
        $Path = $Line.Substring(3)
        if ($Path.StartsWith('"') -and $Path.EndsWith('"')) { $Path = $Path.Substring(1,$Path.Length-2) }
        if ($Path.Contains('\')) { throw "Unsupported escaped Git path: $Line" }
        # Staged changes, deletions, conflicts and changes outside the allowlist always block.
        if ($Kind -notin @('??',' M')) { throw "Commit or unstage/resolve this change first: $Line" }
        $Allowed = $false
        foreach ($AllowedPath in $Paths) {
            if ($Path -ceq $AllowedPath -or $Path.StartsWith("$AllowedPath/",[StringComparison]::Ordinal)) {
                $Allowed = $true
                break
            }
        }
        if (-not $Allowed) { throw "Unapproved local change: $Line. Commit it or explicitly allow only local Content assets." }
    }
    [pscustomobject]@{
        paths=@($Paths | Sort-Object -Unique)
        files=@($Inventory | Sort-Object { $_.path } -Unique)
        git_status=$Status
    }
}
