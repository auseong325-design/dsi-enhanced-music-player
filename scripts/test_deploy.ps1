# Reproduce interrupted deployments on a private local copy, never on a card.
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$base = Join-Path $project '.local\deploy-tests'
$token = [Guid]::NewGuid().ToString('N')
$test = Join-Path $base $token
$stage = Join-Path $test 'staging'
$copy = Join-Path $test 'scripts\deploy_sd.ps1'
$art = Join-Path $test 'artifacts\music'
$real = Join-Path $project 'artifacts\music'
$rom = Join-Path $stage 'roms\dsi_music.nds'
$oldTheme = Join-Path $stage '_dsimusic\themes\crystal\theme.ini'
$legacy = Join-Path $stage 'roms\dsi_player.nds'
$cfg = Join-Path $stage '_dsimusic\settings.dat'
function Assert-Deployment([bool]$Passed, [string]$Message) {
    if (-not $Passed) { throw $Message }
}
function Assert-Rollback {
    Assert-Deployment ((Get-Content -LiteralPath $oldTheme -Raw) -eq 'old theme') 'Lost original theme'
    Assert-Deployment ((Get-Content -LiteralPath $rom -Raw) -eq 'old rom') 'Lost original ROM'
    Assert-Deployment (@(Get-ChildItem -LiteralPath $stage -File -Recurse).Count -eq 4) 'Unexpected file'
}
[IO.Directory]::CreateDirectory($art) | Out-Null
[IO.Directory]::CreateDirectory((Split-Path -Parent $copy)) | Out-Null
[IO.File]::Copy((Join-Path $PSScriptRoot 'deploy_sd.ps1'),$copy)
$themeList = Join-Path $test 'player\tools\themes.txt'
[IO.Directory]::CreateDirectory((Split-Path -Parent $themeList)) | Out-Null
[IO.File]::Copy((Join-Path $project 'player\tools\themes.txt'), $themeList)
$themeCount = @(Get-Content -LiteralPath $themeList).Count
foreach ($file in 'themes','dsi_music.nds','dsi_music.sha256','player-files.sha256') {
    Copy-Item -LiteralPath (Join-Path $real $file) -Destination $art -Recurse
}
[IO.Directory]::CreateDirectory((Split-Path -Parent $rom)) | Out-Null
[IO.Directory]::CreateDirectory((Split-Path -Parent $oldTheme)) | Out-Null
[IO.File]::WriteAllText($legacy, 'legacy')
[IO.File]::WriteAllText($cfg, 'user data')
[IO.File]::WriteAllText($rom, 'old rom')
[IO.File]::WriteAllText($oldTheme, 'old theme')
& $copy -Drive $stage -WhatIf
Assert-Rollback

# Simulate three SD conditions with the target still under .local.
& {
    function Get-Volume { param($DriveLetter)
        [pscustomobject]@{HealthStatus=$health; OperationalStatus='OK'; DriveType='Removable';
            FileSystemLabel=$label; SizeRemaining=512MB}
    }
    function Get-CimInstance { param($ClassName,$Filter) [pscustomobject]@{DirtyBitSet=$dirty} }
    foreach ($condition in 'Warning','dirty','loader') {
        $health=if ($condition -eq 'Warning') { 'Warning' } else { 'Healthy' }
        $dirty=$condition -eq 'dirty'
        $label=if ($condition -eq 'loader') { 'RPI-RP2' } else { 'DSPICO' }
        $errorSeen=$false
        try { & $copy -Drive $stage } catch {
            if ($_ -notmatch 'No writes performed|not SD targets') { throw }
            $errorSeen=$true
        }
        Assert-Deployment $errorSeen "Did not catch $condition"
        Assert-Rollback
    }
}
$listText = [IO.File]::ReadAllText($themeList)
$manifestFile = Join-Path $art 'player-files.sha256'
$manifestText = [IO.File]::ReadAllText($manifestFile)
foreach ($case in 'bad name','duplicate theme','duplicate file','missing file') {
    switch ($case) {
        'bad name' { [IO.File]::AppendAllText($themeList, "../outside") }
        'duplicate theme' { [IO.File]::AppendAllText($themeList, "tape") }
        'duplicate file' { [IO.File]::AppendAllText($manifestFile, ($manifestText -split "\n")[0]) }
        'missing file' { [IO.File]::WriteAllText($manifestFile, $manifestText.Substring($manifestText.IndexOf("`n") + 1)) }
    }
    $failure=$false
    try { & $copy -Drive $stage } catch {
        if ($_ -notmatch 'theme name|duplicate build entry|Incomplete build manifest') { throw }
        $failure=$true
    }
    Assert-Deployment $failure "Did not catch $case"
    Assert-Rollback
    [IO.File]::WriteAllText($themeList, $listText)
    [IO.File]::WriteAllText($manifestFile, $manifestText)
}
$lock = [IO.File]::Open($rom,'Open','Read','Read')
$failure = $false
try {
    & $copy -Drive $stage | Out-Null
} catch {
    if ($_ -notmatch 'Move') { throw }
    $failure=$true
} finally { $lock.Dispose() }
Assert-Deployment $failure 'Lock did not interrupt replacement'
Assert-Rollback
& $copy -Drive $stage | Out-Null
$files = @(Get-ChildItem -LiteralPath $stage -Recurse -File)
Assert-Deployment ($files.Count -eq (3 + 2 * $themeCount)) 'Expected the ROM, all theme pairs and two unrelated files'
Assert-Deployment ((Get-Content -LiteralPath $legacy -Raw) -eq 'legacy') 'Changed original player'
Assert-Deployment ((Get-Content -LiteralPath $cfg -Raw) -eq 'user data') 'Changed settings'
$backups = @(Get-ChildItem -LiteralPath (Join-Path $test '.local\sd-backups') -Recurse -File)
Assert-Deployment ($backups.Count -eq 4) 'Expected previous versions for both transactions'
foreach ($file in $backups) {
    $text = [IO.File]::ReadAllText($file.FullName)
    Assert-Deployment ($text -eq 'old theme' -or $text -eq 'old rom') 'Backup content changed'
}
$again = & $copy -Drive $stage
Assert-Deployment ($again -eq 'All player files already match.') 'Repeated deployment rewrote files'
[IO.File]::AppendAllText((Join-Path $art 'themes\tape\theme.ini'),'bad')
$failure=$false
try { & $copy -Drive $stage } catch {
    if ($_ -notmatch 'Build checksum mismatch') { throw }
    $failure=$true
}
Assert-Deployment $failure 'Modified input not detected'
# An upgrade from the three-ROM layout changes the default player only.
Copy-Item -LiteralPath (Join-Path $real 'themes\tape\theme.ini') -Destination (Join-Path $art 'themes\tape\theme.ini') -Force
$protected = @('roms\dsi_music_usb.nds','roms\dsi_music_wifi.nds','_dsimusic\wifi\pairing.dat',
               '_dsimusic\wifi\random.dat','_dsimusic\settings.dat','music\keep.mp3','roms\dsi_player.nds')
$before = @{}
foreach ($name in $protected) {
    $path = Join-Path $stage $name
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    if (-not (Test-Path -LiteralPath $path)) { [IO.File]::WriteAllText($path, 'keep ' + $name) }
    $before[$name] = (Get-FileHash -LiteralPath $path).Hash
}
[IO.File]::WriteAllText($rom, 'previous normal player')
& $copy -Drive $stage -WhatIf
Assert-Deployment ([IO.File]::ReadAllText($rom) -eq 'previous normal player') 'WhatIf wrote a file'
$upgrade = & $copy -Drive $stage
Assert-Deployment (@($upgrade | Where-Object { $_ -like 'Verified *' }).Count -eq 1) 'Expected just the default ROM to change'
Assert-Deployment ((Get-FileHash -LiteralPath $rom).Hash -eq (Get-FileHash -LiteralPath (Join-Path $real 'dsi_music.nds')).Hash) 'Wrong ROM'
foreach ($name in $protected) {
    Assert-Deployment ((Get-FileHash -LiteralPath (Join-Path $stage $name)).Hash -eq $before[$name]) "Upgrade changed $name"
}
$final = (Resolve-Path -LiteralPath $test).ProviderPath
if ($final -ne [IO.Path]::Combine((Resolve-Path -LiteralPath $base).ProviderPath,$token)) { throw 'Unexpected test path' }
Remove-Item -LiteralPath $final -Recurse -Force
Write-Output 'Deployment PASS: warnings, loader, interrupted update, rollback, backups, checksums, repeat, USB, Wi-Fi and legacy isolation.'
