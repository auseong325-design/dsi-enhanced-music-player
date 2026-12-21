"""Exercise the Windows companion offline, including the actual media worker and rendered skins."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from build_desktop import digest, ROOT, MUSIC


def run(*args, cwd=ROOT):
    subprocess.run(args, cwd=cwd, check=True)


def main():
    if os.name != "nt":
        raise SystemExit("Use Windows with .NET 10 Desktop")
    converter = MUSIC / "PC/Converter"
    if not (converter / ".venv/Scripts/python.exe").is_file():
        raise SystemExit("Run Install-Converter.cmd in artifacts/music/PC before integration tests")
    ffmpeg = shutil.which("ffmpeg") or next((converter / ".venv/Lib/site-packages/imageio_ffmpeg/binaries")
                                           .glob("ffmpeg-*.exe"), None)
    if ffmpeg is None:
        raise SystemExit("Install the conversion tool environment or put ffmpeg on PATH")
    tests = ROOT / "tools/desktop-tests"
    output = MUSIC / "desktop-captures"
    output.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="DSiMusic-tests-") as folder:
        work = Path(folder)
        for ext in ("mp3", "flac"):
            # Reuse the player's own harbor sample as embedded cover art.
            square = ext == "mp3"
            run(ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                "sine=frequency=809:sample_rate=44100:duration=35",
                "-i", ROOT / "docs/DSi-Music/images/photo-jpeg.png", "-map", "0:a", "-map", "1:v",
                "-af", "volume=0.01", "-ac", "2", "-disposition:v", "attached_pic",
                "-c:v", "mjpeg" if square else "png", "-metadata:s:v", "comment=Cover (front)",
                "-vf", ("crop=192:192:32:0" if square else "crop=256:192:0:0") + ",scale=iw*2:ih*2:flags=neighbor",
                "-metadata", "title=한여름의 기억", "-metadata", "artist=BLUE HOUR",
                "-metadata", "album=Travel Diary 2008", work / ("track." + ext))
        captured = MUSIC / "emulator-usb/music-monitor/test-stereo.s16"
        bridge = ["--fixture", captured] if captured.is_file() else []
        if bridge and (MUSIC / "emulator-usb/player-files.sha256").read_bytes() != (MUSIC / "player-files.sha256").read_bytes():
            raise SystemExit("Stale USB capture. Run workspace.py emulate-usb")
        run("dotnet", "run", "--project", tests / "usb", "-c", "Release", "--", *bridge, cwd=work)
        # Run the same external converter layout in a disposable test directory.
        target = work / "app"
        run("dotnet", "build", tests / "ui", "-c", "Release", "-o", target)
        shutil.copytree(converter, target / "Converter")
        run("dotnet", "run", "--project", tests / "media", "-c", "Release")
        run("dotnet", target / "DesktopTests.dll", work / "shots", work,
            MUSIC / "dsi_music.nds")
        ids = (ROOT / "player/tools/themes.txt").read_text("ascii").splitlines()
        names = [name + suffix + ".png" for name in ids for suffix in ("", "-en")]
        shots = {name: digest(work / "shots" / name) for name in names}
        for name in [*names, "convert.png", "transfer.png", "send.png", "linked.png", "receive.png", "mp3.png", "wifi.png", "usb.png", "usb-boot.png", "usb-Speaker.png", "mini.png"]:
            shutil.copyfile(work / "shots" / name, output / name)
        index = {"player": digest(MUSIC / "player-files.sha256"), "files": shots}
        (output / "captures.json").write_text(json.dumps(index, sort_keys=True, indent=2) + "\n", "ascii")
        print("PC capture manifest", len(names), "theme views", output)


if __name__ == "__main__":
    main()
