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
    "player/tools/themes.txt", "player/tools/chimes.py", "scripts/desktop_assets.py",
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
    for name in sorted([p for p in names if p.endswith((".cs", ".csproj"))] + SOURCES):
        data = (subprocess.check_output(["git", "show", "HEAD:" + name], cwd=ROOT)
                if compare else (ROOT / name).read_bytes())
        dest = src / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data.replace(b"\r\n", b"\n"))


def check_engine(src):
    # Reproducibility here uses the exact previously built Python/FFmpeg input.
    engine = MUSIC / "engine/DSi-Media.exe"
    if not engine.is_file():
        raise SystemExit("Build the converter first with scripts/build_media_tool.ps1")
    stamp = engine.with_suffix(".exe.source").read_text("ascii").strip()
    if stamp.splitlines() != [digest(src / "scripts" / name) + "  " + name
                             for name in ("prepare_media.py", "prepare_documents.py")]:
        raise SystemExit("Converter source changed. Rebuild with scripts/build_media_tool.ps1")
    fingerprint = digest(engine)
    if engine.with_suffix(".exe.sha256").read_text("ascii").strip() != f"{fingerprint}  {engine.name}":
        raise SystemExit("Invalid converter checksum")
    print("Embedded conversion engine", fingerprint, flush=True)
    return fingerprint


def build(work, compare):
    src, dst = work / "src", work / "out"
    copy_sources(src, compare)
    engine = check_engine(src)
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
    # Verify the converter from the real single-file build in a disposable directory.
    probe = work / "여름 기록.html"
    probe.write_text("<html><body><p>음악 일기 2008</p></body></html>", encoding="utf8")
    for expected in (0, 1):
        result = subprocess.run([binary, "--convert", "-o", work / "notes", "--", probe], cwd=dst,
                                capture_output=True, timeout=90)
        note = work / "notes" / "여름 기록.md"
        if (result.returncode != expected or not note.exists()
                or "음악 일기 2008" not in note.read_text("utf8")):
            raise SystemExit(f"Embedded HTML conversion or duplicate protection failed: {result}")
    print("Published converter PASS: UTF-8 input, Markdown output, duplicate protected")
    deps = json.loads(next((project / "obj/Release").rglob("DSi-Music.deps.json")).read_bytes())
    assets = json.loads((project / "obj/project.assets.json").read_bytes())
    for name, notices in PACKS.items():
        version, = [key.split("/", 1)[1] for key in deps["libraries"] if key.startswith("runtimepack." + name + "/")]
        for item, dest in notices:
            files = [Path(p) / name.lower() / version / item for p in assets["packageFolders"]]
            shutil.copyfile(next(f for f in files if f.is_file()), dst / dest)
    value = digest(binary)
    (dst / (APP + ".sha256")).write_bytes(f"{value}  {APP}\n".encode("ascii"))
    (dst / (APP + ".inputs")).write_bytes(
        f"{digest(MUSIC/'player-files.sha256')}  player-files.sha256\n{engine}  engine/DSi-Media.exe\n".encode("ascii"))
    for f in sorted(dst.iterdir()):
        final = PC / f.name
        if compare:
            if not final.is_file() or digest(final) != digest(f):
                raise SystemExit(f"Committed build differs: {f.name}")
        else:
            os.replace(f, final)
    print("Windows x64", "reproduced" if compare else "built", APP, value)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", action="store_true", help="Rebuild HEAD with the same engine, compare only")
    if os.name != "nt":
        raise SystemExit("Use Windows Python with the .NET 10 SDK")
    PC.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=PC) as temp:
        build(Path(temp), parser.parse_args().compare)
