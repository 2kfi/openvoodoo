[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = "Medium")]
param(
    [Parameter(Mandatory = $true)]
    [string]$GameExe,

    [ValidateSet("D3D8", "D3D9", "D3D10", "D3D11")]
    [string]$Api,

    [string]$Version,

    [switch]$Hud,

    [switch]$Uninstall,

    [switch]$Force
)

$ErrorActionPreference = "Stop"
$ReleaseApi = "https://api.github.com/repos/doitsujin/dxvk/releases"
$BackupFolderName = ".openvoodoo-dxvk-backup"

function Get-PeArchitecture {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [switch]$RequireDll
    )

    $stream = [System.IO.File]::Open(
        $Path,
        [System.IO.FileMode]::Open,
        [System.IO.FileAccess]::Read,
        [System.IO.FileShare]::Read
    )
    $reader = [System.IO.BinaryReader]::new($stream)
    try {
        if ($stream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5A4D) {
            throw "Not a valid PE executable or DLL (missing MZ header): $Path"
        }

        $stream.Position = 0x3C
        $peOffset = $reader.ReadInt32()
        if ($peOffset -lt 64 -or $peOffset -gt ($stream.Length - 6)) {
            throw "Invalid PE header offset in: $Path"
        }

        $stream.Position = $peOffset
        if ($reader.ReadUInt32() -ne 0x00004550) {
            throw "Not a valid PE executable or DLL (missing PE signature): $Path"
        }

        $machine = $reader.ReadUInt16()
        $characteristics = $reader.ReadUInt16()
        if ($RequireDll -and (($characteristics -band 0x2000) -eq 0)) {
            throw "File is a PE image but is not marked as a DLL: $Path"
        }

        switch ($machine) {
            0x014c { return "x32" }
            0x8664 { return "x64" }
            default {
                throw ("Unsupported PE machine 0x{0:X4} in '{1}'. Only x86 and x64 files are supported." -f $machine, $Path)
            }
        }
    }
    finally {
        $reader.Dispose()
        $stream.Dispose()
    }
}

function Get-Sha256 {
    param([Parameter(Mandatory = $true)][string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Restore-LatestInstallation {
    [CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = "Medium")]
    param(
        [Parameter(Mandatory = $true)][string]$GameDirectory,
        [switch]$ForceRestore
    )

    $backupRoot = Join-Path $GameDirectory $BackupFolderName
    $latestPath = Join-Path $backupRoot "latest.txt"
    if (-not (Test-Path -LiteralPath $latestPath -PathType Leaf)) {
        throw "No OpenVoodoo-managed DXVK installation was found for this game."
    }

    $backupLeaf = (Get-Content -LiteralPath $latestPath -Raw).Trim()
    if ([string]::IsNullOrWhiteSpace($backupLeaf) -or
        [System.IO.Path]::GetFileName($backupLeaf) -ne $backupLeaf) {
        throw "The DXVK backup pointer is invalid. Inspect '$backupRoot' manually."
    }

    $backupDirectory = Join-Path $backupRoot $backupLeaf
    $manifestPath = Join-Path $backupDirectory "manifest.json"
    if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
        throw "The DXVK backup manifest is missing: $manifestPath"
    }

    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $entries = @($manifest.files)
    if ($entries.Count -eq 0) {
        throw "The DXVK backup manifest contains no files."
    }

    $conflicts = @()
    foreach ($entry in $entries) {
        $name = [string]$entry.name
        if ([string]::IsNullOrWhiteSpace($name) -or [System.IO.Path]::GetFileName($name) -ne $name) {
            throw "The DXVK backup manifest contains an unsafe file name."
        }

        $target = Join-Path $GameDirectory $name
        if (Test-Path -LiteralPath $target -PathType Container) {
            throw "Expected a file but found a directory: $target"
        }

        if ($entry.originalExists) {
            $backupName = [string]$entry.backupName
            if ([string]::IsNullOrWhiteSpace($backupName) -or
                [System.IO.Path]::GetFileName($backupName) -ne $backupName) {
                throw "The backup file name for '$name' is invalid."
            }
            $backupPath = Join-Path $backupDirectory $backupName
            if (-not (Test-Path -LiteralPath $backupPath -PathType Leaf)) {
                throw "A required original-file backup is missing: $backupPath"
            }
        }

        if (Test-Path -LiteralPath $target -PathType Leaf) {
            $currentHash = Get-Sha256 -Path $target
            if (-not $ForceRestore -and
                $entry.installedSha256 -and
                $currentHash -ne ([string]$entry.installedSha256).ToLowerInvariant()) {
                $conflicts += $name
            }
        }
    }

    if ($conflicts.Count -gt 0) {
        throw ("These files changed since DXVK was installed: {0}. Review them first, or pass -Force to restore the saved originals anyway." -f ($conflicts -join ", "))
    }

    if (-not $PSCmdlet.ShouldProcess($GameDirectory, "Restore the previous files from '$backupLeaf'")) {
        return
    }

    foreach ($entry in $entries) {
        $name = [string]$entry.name
        $target = Join-Path $GameDirectory $name

        if ($entry.originalExists) {
            $backupPath = Join-Path $backupDirectory ([string]$entry.backupName)
            Copy-Item -LiteralPath $backupPath -Destination $target -Force
            Write-Host "Restored $name"
        }
        else {
            if (Test-Path -LiteralPath $target -PathType Leaf) {
                Remove-Item -LiteralPath $target -Force
            }
            Write-Host "Removed $name (it did not exist before DXVK was installed)"
        }
    }

    Remove-Item -LiteralPath $latestPath -Force
    Write-Host "Rollback complete. Original backups were retained at: $backupDirectory"
}

if (-not (Test-Path -LiteralPath $GameExe -PathType Leaf)) {
    throw "Game executable not found: $GameExe"
}
$gamePath = [System.IO.Path]::GetFullPath((Resolve-Path -LiteralPath $GameExe).Path)
$gameDirectory = Split-Path -Parent $gamePath

if ($Uninstall) {
    Restore-LatestInstallation -GameDirectory $gameDirectory -ForceRestore:$Force
    return
}

if (-not $Api) {
    throw "Choose an API with -Api D3D8, D3D9, D3D10, or D3D11."
}

$architecture = Get-PeArchitecture -Path $gamePath
$requiredDlls = switch ($Api) {
    "D3D8"  { @("d3d8.dll", "d3d9.dll") }
    "D3D9"  { @("d3d9.dll") }
    "D3D10" { @("d3d10core.dll", "d3d11.dll", "dxgi.dll") }
    "D3D11" { @("d3d11.dll", "dxgi.dll") }
}

$backupRoot = Join-Path $gameDirectory $BackupFolderName
$latestPath = Join-Path $backupRoot "latest.txt"
if (Test-Path -LiteralPath $latestPath -PathType Leaf) {
    throw "This game already has an OpenVoodoo-managed DXVK install. Run this script with -Uninstall before installing another version."
}

$headers = @{
    "User-Agent" = "OpenVoodoo-DXVK-Installer"
    "Accept"     = "application/vnd.github+json"
}
if ([string]::IsNullOrWhiteSpace($Version)) {
    $releaseUri = "$ReleaseApi/latest"
}
else {
    $tag = $Version.Trim()
    if (-not $tag.StartsWith("v", [System.StringComparison]::OrdinalIgnoreCase)) {
        $tag = "v$tag"
    }
    $releaseUri = "$ReleaseApi/tags/$([System.Uri]::EscapeDataString($tag))"
}

Write-Host "Reading DXVK release metadata from the official doitsujin/dxvk GitHub repository..."
$release = Invoke-RestMethod -Uri $releaseUri -Headers $headers -Method Get
$asset = @($release.assets | Where-Object {
    $_.name -match '^dxvk-[0-9][0-9A-Za-z._-]*\.tar\.gz$' -and
    $_.browser_download_url -like "https://github.com/doitsujin/dxvk/releases/download/*"
} | Select-Object -First 1)

if ($asset.Count -ne 1) {
    throw "No official DXVK binary .tar.gz asset was found in release '$($release.tag_name)'."
}

$asset = $asset[0]
$releaseTag = [string]$release.tag_name
$safeTag = [regex]::Replace($releaseTag, "[^A-Za-z0-9._-]", "_")
$stamp = [DateTime]::UtcNow.ToString("yyyyMMddTHHmmssfffZ")
$backupLeaf = "$safeTag-$stamp"
$backupDirectory = Join-Path $backupRoot $backupLeaf

$action = "Download DXVK $releaseTag and install $Api ($architecture) game-local DLLs"
if (-not $PSCmdlet.ShouldProcess($gameDirectory, $action)) {
    return
}

$tempDirectory = Join-Path ([System.IO.Path]::GetTempPath()) ("openvoodoo-dxvk-" + [Guid]::NewGuid().ToString("N"))
$archivePath = Join-Path $tempDirectory ([string]$asset.name)
$extractDirectory = Join-Path $tempDirectory "extract"
$records = @()
$backupCreated = $false

try {
    New-Item -ItemType Directory -Path $tempDirectory -Force | Out-Null
    New-Item -ItemType Directory -Path $extractDirectory -Force | Out-Null

    Write-Host "Downloading $($asset.name) from the official DXVK release..."
    Invoke-WebRequest -Uri $asset.browser_download_url -Headers $headers -OutFile $archivePath -UseBasicParsing

    $downloadHash = Get-Sha256 -Path $archivePath
    if ($asset.digest -and ([string]$asset.digest -match '^sha256:([0-9a-fA-F]{64})$')) {
        $expectedHash = $Matches[1].ToLowerInvariant()
        if ($downloadHash -ne $expectedHash) {
            throw "DXVK archive SHA-256 mismatch. Expected $expectedHash, got $downloadHash."
        }
        Write-Host "Verified archive SHA-256 against the GitHub release asset digest."
    }
    else {
        Write-Warning "GitHub did not provide an asset SHA-256 digest. Download hash: $downloadHash"
    }

    $tar = Get-Command -Name "tar.exe" -ErrorAction SilentlyContinue
    if (-not $tar) {
        throw "tar.exe was not found. Install a Windows version that includes tar.exe, or extract the official DXVK .tar.gz archive manually."
    }

    & $tar.Source -xzf $archivePath -C $extractDirectory
    if ($LASTEXITCODE -ne 0) {
        throw "tar.exe failed to extract the DXVK archive (exit code $LASTEXITCODE)."
    }

    $releaseDirectory = Get-ChildItem -LiteralPath $extractDirectory -Directory | Where-Object {
        (Test-Path -LiteralPath (Join-Path $_.FullName "x32") -PathType Container) -and
        (Test-Path -LiteralPath (Join-Path $_.FullName "x64") -PathType Container)
    } | Select-Object -First 1

    if (-not $releaseDirectory) {
        throw "The DXVK archive did not contain the expected x32 and x64 folders."
    }

    $architectureDirectory = Join-Path $releaseDirectory.FullName $architecture
    $plan = @()
    foreach ($name in $requiredDlls) {
        $source = Join-Path $architectureDirectory $name
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
            throw "The selected DXVK release is missing required file '$name' in '$architecture'."
        }

        $sourceArchitecture = Get-PeArchitecture -Path $source -RequireDll
        if ($sourceArchitecture -ne $architecture) {
            throw "Architecture mismatch for '$name': expected $architecture, found $sourceArchitecture."
        }

        $target = Join-Path $gameDirectory $name
        if (Test-Path -LiteralPath $target -PathType Container) {
            throw "Expected a DLL file but found a directory: $target"
        }
        if (Test-Path -LiteralPath $target -PathType Leaf) {
            $existingItem = Get-Item -LiteralPath $target -Force
            if (($existingItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
                throw "Refusing to replace a reparse-point DLL path: $target"
            }
        }

        $plan += [pscustomobject]@{
            Name   = $name
            Source = $source
            Target = $target
            Text   = $null
        }
    }

    if ($Hud) {
        $configPath = Join-Path $gameDirectory "dxvk.conf"
        if (Test-Path -LiteralPath $configPath -PathType Container) {
            throw "Expected a dxvk.conf file but found a directory: $configPath"
        }

        $existingConfig = ""
        if (Test-Path -LiteralPath $configPath -PathType Leaf) {
            $existingConfig = Get-Content -LiteralPath $configPath -Raw
        }

        if ($existingConfig -match '(?im)^\s*dxvk\.hud\s*=') {
            Write-Warning "dxvk.conf already defines dxvk.hud. Leaving your existing HUD setting unchanged."
        }
        else {
            $configText = $existingConfig
            if ($configText.Length -gt 0 -and -not $configText.EndsWith([System.Environment]::NewLine)) {
                $configText += [System.Environment]::NewLine
            }
            $configText += [System.Environment]::NewLine +
                "# Added by OpenVoodoo's DXVK installer. Edit or remove this line as needed." +
                [System.Environment]::NewLine + "dxvk.hud = fps,devinfo" + [System.Environment]::NewLine
            $plan += [pscustomobject]@{
                Name   = "dxvk.conf"
                Source = $null
                Target = $configPath
                Text   = $configText
            }
        }
    }

    New-Item -ItemType Directory -Path $backupDirectory -Force | Out-Null
    $backupCreated = $true

    foreach ($item in $plan) {
        $originalExists = Test-Path -LiteralPath $item.Target -PathType Leaf
        $backupName = $null
        if ($originalExists) {
            $backupName = $item.Name
            Copy-Item -LiteralPath $item.Target -Destination (Join-Path $backupDirectory $backupName) -Force
        }

        $record = @{
            Name            = $item.Name
            OriginalExists  = $originalExists
            BackupName      = $backupName
            InstalledSha256 = $null
            Touched         = $true
        }
        $records += $record

        if ($null -ne $item.Source) {
            Copy-Item -LiteralPath $item.Source -Destination $item.Target -Force
        }
        else {
            [System.IO.File]::WriteAllText(
                $item.Target,
                [string]$item.Text,
                [System.Text.UTF8Encoding]::new($false)
            )
        }

        $record.InstalledSha256 = Get-Sha256 -Path $item.Target
        Write-Host "Installed $($item.Name)"
    }

    $manifestFiles = @($records | ForEach-Object {
        [ordered]@{
            name            = $_.Name
            originalExists  = $_.OriginalExists
            backupName      = $_.BackupName
            installedSha256 = $_.InstalledSha256
        }
    })
    $manifest = [ordered]@{
        schemaVersion  = 1
        gameExe        = $gamePath
        api            = $Api
        architecture   = $architecture
        dxvkVersion    = $releaseTag
        archiveName    = [string]$asset.name
        archiveSha256  = $downloadHash
        installedAtUtc = [DateTime]::UtcNow.ToString("o")
        files          = $manifestFiles
    }

    [System.IO.File]::WriteAllText(
        (Join-Path $backupDirectory "manifest.json"),
        ($manifest | ConvertTo-Json -Depth 6),
        [System.Text.UTF8Encoding]::new($false)
    )
    [System.IO.File]::WriteAllText(
        $latestPath,
        $backupLeaf,
        [System.Text.UTF8Encoding]::new($false)
    )

    Write-Host ""
    Write-Host "DXVK $releaseTag installed for $Api ($architecture)."
    Write-Host "Game folder: $gameDirectory"
    Write-Host "Backup: $backupDirectory"
    Write-Host ("Rollback: .\scripts\install_dxvk.ps1 -GameExe {0} -Uninstall" -f $gamePath)
    Write-Host "DXVK does not support Direct3D 12. This installer does not modify d3d12.dll."
}
catch {
    Write-Warning "DXVK installation failed: $($_.Exception.Message)"
    for ($i = $records.Count - 1; $i -ge 0; $i--) {
        $record = $records[$i]
        $target = Join-Path $gameDirectory $record.Name
        if ($record.OriginalExists -and $record.BackupName) {
            $backupPath = Join-Path $backupDirectory $record.BackupName
            if (Test-Path -LiteralPath $backupPath -PathType Leaf) {
                Copy-Item -LiteralPath $backupPath -Destination $target -Force
            }
        }
        elseif ($record.Touched -and (Test-Path -LiteralPath $target -PathType Leaf)) {
            Remove-Item -LiteralPath $target -Force
        }
    }

    if ($backupCreated -and (Test-Path -LiteralPath $backupDirectory -PathType Container)) {
        Remove-Item -LiteralPath $backupDirectory -Recurse -Force
    }
    throw
}
finally {
    if (Test-Path -LiteralPath $tempDirectory -PathType Container) {
        Remove-Item -LiteralPath $tempDirectory -Recurse -Force
    }
}
