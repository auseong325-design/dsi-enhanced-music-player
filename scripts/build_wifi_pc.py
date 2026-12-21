"""Build only the Windows Wi-Fi client. Never copy any machine or pairing data."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PC = ROOT / "artifacts/music/PC"
APP = "DSi-WiFi.exe"
SOURCES = ("DSi-WiFi.csproj", "DeviceLink.cs", "IDeviceLink.cs", "LinkForm.cs",
           "Pairing.cs", "Program.cs", "Wire.cs")
PACKS = {
    "Microsoft.NETCore.App.Runtime.win-x64": (
        ("LICENSE.TXT", "DotNet-LICENSE.txt"), ("THIRD-PARTY-NOTICES.TXT", "DotNet-THIRD-PARTY-NOTICES.txt")),
    "Microsoft.WindowsDesktop.App.Runtime.win-x64": (("LICENSE", "WindowsDesktop-LICENSE.txt"),),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(work, compare):
    src = work / "src"
    dst = work / "out"
    src.mkdir()
    for file in SOURCES:
        if compare:
            data = subprocess.check_output(["git", "show", "HEAD:tools/wifi/" + file], cwd=ROOT)
        else:
            data = (ROOT / "tools/wifi" / file).read_bytes()
        (src / file).write_bytes(data.replace(b"\r\n", b"\n"))
    subprocess.run(["dotnet", "publish", SOURCES[0], "-c", "Release", "-r", "win-x64",
                    "--self-contained", "true", "-p:PublishSingleFile=true", "-p:EnableCompressionInSingleFile=true",
                    "-p:IncludeNativeLibrariesForSelfExtract=true", "-p:PathMap=" + str(src) + "=/src",
                    "--nologo", "-o", dst], cwd=src, check=True)
    if [p.name for p in dst.iterdir()] != [APP]:
        raise SystemExit("Expected exactly one standalone Windows executable")
    binary = dst / APP
    if subprocess.run([binary, "--invalid"], cwd=dst, timeout=60).returncode != 2:
        raise SystemExit("Windows bundle startup failed")
    deps = json.loads(next((src / "obj/Release").rglob("DSi-WiFi.deps.json")).read_bytes())
    assets = json.loads((src / "obj/project.assets.json").read_bytes())
    for name, notices in PACKS.items():
        version, = [key.split("/", 1)[1] for key in deps["libraries"] if key.startswith("runtimepack." + name + "/")]
        for item, dest in notices:
            files = [Path(p) / name.lower() / version / item for p in assets["packageFolders"]]
            shutil.copyfile(next(f for f in files if f.is_file()), dst / dest)
    value = digest(binary)
    (dst / (APP + ".sha256")).write_bytes(f"{value}  {APP}\n".encode("ascii"))
    for f in dst.iterdir():
        final = PC / f.name
        if compare:
            if not final.is_file() or digest(final) != digest(f):
                raise SystemExit(f"Committed build differs: {f.name}")
        else:
            os.replace(f, final)
    print("Windows x64", "reproduced" if compare else "built", APP, value)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", action="store_true", help="Rebuild HEAD without replacing installed outputs")
    if os.name != "nt":
        raise SystemExit("Use Windows Python with the .NET 10 SDK")
    PC.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=PC) as temp:
        build(Path(temp), parser.parse_args().compare)
