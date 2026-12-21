"""Build the standalone Windows USB monitor and run its offline audio tests."""
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "tools" / "usb-audio"
APP = "DSi-USB-Audio.exe"


def compiler():
    if os.name != "nt":
        raise SystemExit("The PC monitor build uses the Windows .NET SDK and .NET Framework 4.8.")
    sdk = subprocess.check_output(["dotnet", "--list-sdks"], text=True).splitlines()
    if not sdk:
        raise SystemExit("Install a Windows .NET SDK with Roslyn.")
    version, folder = sdk[-1].rstrip("]").split(" [", 1)
    csc = Path(folder) / version / "Roslyn/bincore/csc.dll"
    framework = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319"
    references = ["mscorlib", "System", "System.Core", "System.Drawing", "System.Windows.Forms"]
    return ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:5",
            "-optimize+", "-deterministic+", "-codepage:65001", "-platform:x64", "-warnaserror+",
            *["-r:" + str(framework / (name + ".dll")) for name in references]]


def build(windows=False, bridge=False):
    common = [SRC / (name + ".cs") for name in ("WindowsAudio", "AudioRing", "AudioLink", "MonitorForm")]
    flags = compiler()
    out = ROOT / "artifacts/music/PC"
    evidence = ROOT / "artifacts/music/experiments/usb-pc"
    with tempfile.TemporaryDirectory() as folder:
        temp = Path(folder)
        command = [*flags, "-target:winexe", "-out:" + APP, *common, SRC / "Program.cs"]
        subprocess.run(command, cwd=temp, check=True)
        check = temp / "repeat"
        check.mkdir()
        subprocess.run(command, cwd=check, check=True)
        data = (temp / APP).read_bytes()
        if (check / APP).read_bytes() != data:
            raise SystemExit("Non-reproducible PC monitor")
        subprocess.run([*flags, "-target:exe", "-out:test.exe", *common, SRC / "tests/RingTests.cs",
                        SRC / "tests/BridgeTests.cs", SRC / "tests/AudioTests.cs"], cwd=temp, check=True)
        args = [temp / "test.exe"]
        if windows:
            args.append("--windows")
        if bridge:
            usb = evidence.parent / "usb"
            summary = (usb / "emulator-usb/summary.txt").read_text(encoding="ascii").splitlines()
            digest = sha256((usb / "dsi_music_usb.nds").read_bytes()).hexdigest()
            if not any(row.startswith(digest + "  ") for row in summary):
                raise SystemExit("Run workspace.py emulate-usb on this build first")
            sample = usb / "emulator-usb/music-monitor/test-stereo.s16"
            if sample.stat().st_size != 48000 * 4:
                raise SystemExit("Truncated stereo test fixture")
            shutil.copyfile(sample, temp / "test-stereo.s16")
            args.append("--bridge")
        test = subprocess.run(args, cwd=temp, check=True, stdout=subprocess.PIPE, timeout=180)
        log = test.stdout.decode("ascii").replace("\r\n", "\n")
        print(log, end="")
        digest = sha256(data).hexdigest() + "  " + APP + "\n"
        evidence.mkdir(parents=True, exist_ok=True)
        out.mkdir(parents=True, exist_ok=True)
        for shot in temp.glob("monitor-*.png"):
            shutil.copyfile(shot, evidence / shot.name)
        (evidence / ("windows.txt" if windows else "ring.txt")).write_text(
            digest + log, encoding="ascii", newline="\n")
        (out / APP).write_bytes(data)
        (out / (APP + ".sha256")).write_text(digest, encoding="ascii", newline="\n")
        print("Reproduced", digest.strip())


if __name__ == "__main__":
    if set(sys.argv[1:]) - {"--windows", "--bridge"}:
        raise SystemExit("Usage: python scripts/build_usb_audio.py [--windows] [--bridge]")
    build("--windows" in sys.argv, "--bridge" in sys.argv)
