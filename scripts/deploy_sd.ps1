# One integrated player and its standard theme files. All originals are backed up locally before a rename.
[CmdletBinding(SupportsShouldProcess)]
param([Parameter(Mandatory)][string]$Drive)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$art = Join-Path $project 'artifacts\music'
if ($Drive -match '^[A-Za-z]:$') { $Drive += '\' }
$root = Get-Item -LiteralPath $Drive -Force
if (-not $root.PSIsContainer -or $root.PSProvider.Name -ne 'FileSystem' -or
    $root.FullName -notmatch '^[A-Za-z]:\\') {
    throw 'Expected a mounted SD root or a local staging directory.'
}

function Assert-DirectPath([string]$Path) {
    while ($Path) {
        if (Test-Path -LiteralPath $Path) {
            $item = Get-Item -LiteralPath $Path -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Refusing a redirected path $Path"
            }
        }
        $Path = Split-Path -Parent $Path
    }
}
function Get-PlayerDigest([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

$files = [ordered]@{}
$manifestName = 'player-files.sha256'
$themes = @(Get-Content -LiteralPath (Join-Path $project 'player\tools\themes.txt'))
# The player lists up to 32 installed packs (MAX_SKINS in skin.c).
if (!$themes.Count -or $themes.Count -gt 32) { throw 'Invalid theme count' }
foreach ($theme in $themes) {
    if ($theme -cnotmatch '^[a-z][a-z0-9_]{0,30}$' -or $files.Contains("themes\$theme\theme.ini")) {
        throw 'Invalid or duplicate theme name'
    }
    foreach ($name in 'theme.ini','theme.pak') {
        $files["themes\$theme\$name"] = "_dsimusic\themes\$theme\$name"
    }
}
# Switch the executable last so an interrupted update retains the current ROM.
$files['dsi_music.nds'] = 'roms\dsi_music.nds'
$manifest = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $art $manifestName)) {
    if ($line -notmatch '^([a-fA-F0-9]{64})  (.+)$') { throw 'Invalid build manifest' }
    $entry = $Matches[2].Replace('/','\')
    if (!$files.Contains($entry) -or $manifest.ContainsKey($entry)) { throw 'Unexpected or duplicate build entry' }
    $manifest[$entry] = $Matches[1]
}
if ($manifest.Count -ne $files.Count) { throw 'Incomplete build manifest' }
$expected = ((Get-Content -LiteralPath (Join-Path $art 'dsi_music.sha256') -Raw) -split '\s+')[0]
if ($manifest['dsi_music.nds'] -ne $expected) { throw 'Build checksum mismatch' }
$transaction = [Guid]::NewGuid().ToString('N')
$backup = Join-Path $project ".local\sd-backups\$transaction"
$changes = @()
$bytes = 0L
foreach ($src in $files.Keys) {
    $source = Join-Path $art $src
    $dst = Join-Path $root.FullName $files[$src]
    Assert-DirectPath $dst
    if ((Get-PlayerDigest $source) -ne $manifest[$src]) { throw "Build checksum mismatch for $src" }
    $original = $null
    if (Test-Path -LiteralPath $dst) {
        if (-not (Test-Path -LiteralPath $dst -PathType Leaf)) { throw "File expected at $dst" }
        $original = Get-PlayerDigest $dst
        if ($original -eq $manifest[$src]) { continue }
    }
    $bytes += (Get-Item -LiteralPath $source).Length
    $changes += [pscustomobject]@{
        Source=$source; Target=$dst; Hash=$manifest[$src]; Original=$original
        Backup=(Join-Path $backup $files[$src]); New="$dst.$transaction.new"
        Old="$dst.$transaction.old"; Moved=$false; Installed=$false
    }
}
if (-not $changes.Count) { Write-Output 'All player files already match.'; return }
if (-not $PSCmdlet.ShouldProcess($root.FullName, "Update and verify $($changes.Count) player files")) { return }
$letter = $root.FullName.Substring(0,1)
$volume = Get-Volume -DriveLetter $letter
$disk = Get-CimInstance -ClassName Win32_Volume -Filter "DriveLetter='${letter}:'"
if ($null -eq $disk -or $volume.HealthStatus -ne 'Healthy' -or
    ($volume.OperationalStatus -join ',') -ne 'OK' -or $disk.DirtyBitSet) {
    throw "Volume $letter reports a warning, dirty flag or unknown status. No writes performed."
}
if ($volume.FileSystemLabel -eq 'RPI-RP2' -or
    ($root.FullName.Length -eq 3 -and $volume.DriveType -eq 'Fixed' -and $env:SystemDrive -eq "${letter}:")) {
    throw 'The RP2040 loader and system drive root are not SD targets.'
}
if ($volume.SizeRemaining -lt $bytes + 1MB) { throw 'Not enough free space to stage the update.' }
Assert-DirectPath $backup

try {
    foreach ($item in $changes) {
        if ($item.Original) {
            [IO.Directory]::CreateDirectory((Split-Path -Parent $item.Backup)) | Out-Null
            [IO.File]::Copy($item.Target, $item.Backup)
            if ((Get-PlayerDigest $item.Backup) -ne $item.Original) { throw "Backup mismatch $($item.Target)" }
        }
    }
    if (Test-Path -LiteralPath $backup) { Write-Output "Backed up previous files in $backup" }
    foreach ($item in $changes) {
        [IO.Directory]::CreateDirectory((Split-Path -Parent $item.Target)) | Out-Null
        [IO.File]::Copy($item.Source, $item.New)
        $stream = [IO.File]::Open($item.New, 'Open', 'ReadWrite', 'None')
        try { $stream.Flush($true) } finally { $stream.Dispose() }
        if ((Get-PlayerDigest $item.New) -ne $item.Hash) { throw "Staging mismatch $($item.New)" }
    }
    foreach ($item in $changes) {
        if ($item.Original) {
            if ((Get-PlayerDigest $item.Target) -ne $item.Original) { throw "File changed $($item.Target)" }
            [IO.File]::Move($item.Target, $item.Old)
            $item.Moved = $true
        }
        [IO.File]::Move($item.New, $item.Target)
        $item.Installed = $true
        if ((Get-PlayerDigest $item.Target) -ne $item.Hash) { throw "Readback mismatch $($item.Target)" }
        Write-Output "Verified $($item.Target)"
    }
} catch {
    $reason = $_
    for ($i=$changes.Count-1; $i -ge 0; $i--) {
        $item = $changes[$i]
        try {
            if ($item.Installed -and (Get-PlayerDigest $item.Target) -eq $item.Hash) {
                [IO.File]::Move($item.Target, $item.New)
            }
            if ($item.Moved) {
                [IO.File]::Move($item.Old, $item.Target)
                if ((Get-PlayerDigest $item.Target) -ne $item.Original) { throw 'Restored file differs' }
            }
            if (Test-Path -LiteralPath $item.New -PathType Leaf) {
                Remove-Item -LiteralPath $item.New -Force
            }
        } catch {
            Write-Warning "Recovery incomplete at $($item.Target). Local originals in $backup. $_"
        }
    }
    throw $reason
}
foreach ($item in $changes) {
    if ($item.Moved -and (Get-PlayerDigest $item.Old) -eq $item.Original) {
        Remove-Item -LiteralPath $item.Old -Force
    }
}
