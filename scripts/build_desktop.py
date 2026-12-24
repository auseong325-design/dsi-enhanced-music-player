"""Build the all-in-one Windows companion, or compare HEAD against a previous output."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from build_wifi_pc import PACKS

ROOT = Path(__file__).resolve().parents[1]
MUSIC = ROOT / "artifacts/music"
PC = MUSIC / "PC"
APP = "DSi-Music.exe"
SOURCES = [
    "player/arm9/data/font12.bin", "player/arm9/data/font16.bin",
    "player/tools/themes.txt", "player/tools/chimes.py", "player/tools/make_theme.py", "scripts/desktop_assets.py",
    *(f"player/tools/pocket/{file}.py" for file in ("__init__", "covers", "era", "handset", "keys", "paint", "west")),
    "scripts/prepare_media.py", "scripts/prepare_documents.py",
    *(f"tools/wifi/{file}.cs" for file in ("DeviceLink", "IDeviceLink", "Pairing", "Wire")),
    *(f"tools/usb-audio/{file}.cs" for file in ("WindowsAudio", "AudioLink", "AudioRing")),
]


def digest(path):
    with Path(path).open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def copy_sources(src, compare):
    if compare:
        names = subprocess.check_output(["git", "ls-tree", "-r", "--name-only", "HEAD", "tools/desktop"],
                                        cwd=ROOT).decode("utf-8").splitlines()
    else:
        names = [p.relative_to(ROOT).as_posix() for sub in ("", "usb", "converter")
                 for p in (ROOT / "tools/desktop" / sub).glob("*") if p.is_file()]
    for name in sorted([p for p in names if p.endswith((".cs", ".csproj", ".ico"))] + SOURCES):
        data = (subprocess.check_output(["git", "show", "HEAD:" + name], cwd=ROOT)
                if compare else (ROOT / name).read_bytes())
        dest = src / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data if name.endswith((".bin", ".ico")) else data.replace(b"\r\n", b"\n"))


def build(work, compare):
    src, dst = work / "src", work / "out"
    copy_sources(src, compare)
    project = src / "tools/desktop"
    subprocess.run(["dotnet", "publish", "DSi-Music.csproj", "-c", "Release", "-r", "win-x64",
                    "--self-contained", "true", "-p:PublishSingleFile=true", "-p:EnableCompressionInSingleFile=true",
                    "-p:IncludeNativeLibrariesForSelfExtract=true", "-p:PathMap=" + str(src) + "=/src",
                    "-p:MusicRoot=" + str(MUSIC), "--nologo", "-o", dst], cwd=project, check=True)
    if [p.name for p in dst.iterdir()] != [APP]:
        raise SystemExit("Expected a single portable executable")
    binary = dst / APP
    for option, expected in [("--invalid", (2,)), ("--check-resources", (0,)), ("--check-lan", (0, 6))]:
        rc = subprocess.run([binary, option], cwd=dst, timeout=90).returncode
        if rc not in expected:
            raise SystemExit(f"{APP} {option} failed ({rc})")
    deps = json.loads(next((project / "obj/Release").rglob("DSi-Music.deps.json")).read_bytes())
    assets = json.loads((project / "obj/project.assets.json").read_bytes())
    for name, notices in PACKS.items():
        version, = [key.split("/", 1)[1] for key in deps["libraries"] if key.startswith("runtimepack." + name + "/")]
        for item, dest in notices:
            files = [Path(p) / name.lower() / version / item for p in assets["packageFolders"]]
            shutil.copyfile(next(f for f in files if f.is_file()), dst / dest)
    for notice in ("Galmuri-OFL.txt", "Noto-OFL.txt"):
        path = "player/fonts/" + notice
        data = (subprocess.check_output(["git", "show", "HEAD:" + path], cwd=ROOT)
                if compare else (ROOT / path).read_bytes())
        (dst / notice).write_bytes(data)
    value = digest(binary)
    (dst / (APP + ".sha256")).write_bytes(f"{value}  {APP}\n".encode("ascii"))
    (dst / (APP + ".inputs")).write_bytes(
        f"{digest(MUSIC/'player-files.sha256')}  player-files.sha256\nexternal-converter\n".encode("ascii"))
    for f in sorted(dst.iterdir()):
        final = PC / f.name
        if compare:
            if not final.is_file() or digest(final) != digest(f):
                raise SystemExit(f"Committed build differs: {f.name}")
        else:
            os.replace(f, final)
    for name, target in (("Install-Converter.cmd", "Install-Converter.cmd"),
                         ("requirements-media.txt", "Converter/requirements.txt"),
                         ("prepare_media.py", "Converter/prepare_media.py"),
                         ("prepare_documents.py", "Converter/prepare_documents.py")):
        path = "scripts/" + name
        final = PC / target
        if compare:
            data = subprocess.check_output(["git", "show", "HEAD:" + path], cwd=ROOT)
            if final.read_bytes().replace(b"\r\n", b"\n") != data.replace(b"\r\n", b"\n"):
                raise SystemExit(f"Committed converter differs: {name}")
        else:
            final.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / path, final)
    print("Windows x64", "reproduced" if compare else "built", APP, value)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", action="store_true", help="Rebuild HEAD with external conversion, compare only")
    if os.name != "nt":
        raise SystemExit("Use Windows Python with the .NET 10 SDK")
    PC.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=PC) as temp:
        build(Path(temp), parser.parse_args().compare)
