# Invoke with a dedicated Python environment. Pin the versions used to
# generate the local Windows tool, keeping the player build independent.
[CmdletBinding()]
param([string]$Python = "python")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$spec = Join-Path $root ".local\media-build"
$out = Join-Path $root "artifacts\music\engine"
New-Item -ItemType Directory -Path $spec, $out -Force | Out-Null
& $Python -X utf8 -m PyInstaller --noconfirm --clean --onefile --console --noupx --name "DSi-Media" --workpath "$spec\work" --specpath "$spec" --distpath $out --collect-all imageio_ffmpeg --collect-all pypdfium2_raw --collect-all pypdfium2 --collect-all pillow_heif --hidden-import _pillow_heif --exclude-module reportlab "$PSScriptRoot\prepare_media.py"
if ($LASTEXITCODE) { throw "Could not package the Windows media tool" }
$exe = Join-Path $out 'DSi-Media.exe'
& $exe --help
if ($LASTEXITCODE) { throw "Could not start the Windows media tool" }
$sha = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$exe.sha256", "$sha  DSi-Media.exe"+[char]10)
& $Python -X utf8 (Join-Path $PSScriptRoot 'media_notices.py') $out --exe $exe
if ($LASTEXITCODE) { throw 'Could not collect media notices' }
Write-Output "$exe  $sha"
