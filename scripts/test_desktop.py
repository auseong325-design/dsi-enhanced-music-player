"""Exercise the Windows companion offline, including the actual media worker and rendered skins."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from build_desktop import digest, ROOT, MUSIC


# Views besides the themes. Missing files fail the run: each comes from a test.
VIEWS = [
    "lagoon-sharp.png", "ipod-sharp.png", "classicamp-sharp.png", "luna-sharp.png", "itunes-flow-sharp.png",
    "ipod-menu.png", "ipod-songs.png", "ipod-album.png",
    "classicamp-player-sharp.png", "diner-player-sharp.png", "luna-player-sharp.png",
    "classicamp-player.png", "diner-player.png", "luna-player.png",
    "classicamp-library.png", "diner-library.png", "luna-library.png",
    "itunes-flow.png", "itunes-flow-en.png", "ipod-deck.png",
    "convert.png", "transfer.png", "send.png", "linked.png", "receive.png", "mp3.png", "wifi.png",
    "usb.png", "usb-boot.png", "usb-Speaker.png", "mini.png",
    # 0.54: library (practical) layout, scale, pointer drags, search and sort.
    "library-view.png", "music-search.png", "library-sorted.png", "library-usb-boot.png", "library-skins.png",
    # The same three in English for the English documents.
    "library-view-en.png", "music-search-en.png", "library-usb-boot-en.png",
    "layout-library.png", "scale-75.png", "scale-150.png", "scale-limited.png",
    "drag-ds.png", "drag-library.png", "drag-ds-90.png", "drag-library-90.png",
    "remote-ds.png", "remote-library.png",
    # 0.54: lyrics, the live display and the small overlays.
    "lyrics-ds.png", "lyrics-mini.png", "folder-wave.png", "studio-level.png", "desk-line.png", "notice.png",
    # 1.0: without the icon beside the wordmark.
    "no-icon-ds.png", "no-icon-library.png", "no-icon-classic.png", "no-icon-mini.png", "notice-no-icon.png",
    # 0.60: the drawer page.
    "drawer-photo.png", "drawer-photo-en.png", "drawer-memo.png", "drawer-diary.png", "drawer-film.png", "drawer-making.png",
    "drawer-voice.png", "drawer-tape.png", "drawer-stamps.png", "drawer-send.png", "drawer-edit.png", "drawer-bin.png",
    "drawer-large.png", "drawer-none.png", "drawer-gone.png",
    # 0.62: the song of this PC on the DSi.
    "song-off.png", "song-waiting.png", "song-playing.png", "song-note.png", "song-crystal-en.png", "song-library-crystal.png",
]


# Songs for the gallery captures: invented titles, artists and albums, no real
# recordings or names. tools/desktop-tests/ui/Program.cs (Captures) lists the same six.
GALLERY = [
    ("01 summer.mp3", "여름의 시작", "파란 오후", "작은 라디오 2008", 196, 523),
    ("02 blue.mp3", "Blue Hour", "Paper Lantern", "Night Bus", 242, 587),
    ("03 sea.mp3", "바다 위의 라디오", "파란 오후", "작은 라디오 2008", 218, 659),
    ("04 drive.mp3", "Night Drive", "Paper Lantern", "Night Bus", 174, 698),
    ("05 rain.mp3", "빗소리 정류장", "모래시계", "창가의 오후", 261, 784),
    ("06 stars.mp3", "Starlit Arcade", "Pixel Garden", "8-Bit Holiday", 187, 880),
]


def run(*args, cwd=ROOT):
    subprocess.run(args, cwd=cwd, check=True)


def together(jobs):
    """Run independent test programs at once. Print each log in turn, then fail if any failed."""
    started = []
    for name, args, cwd, *more in jobs:
        log = tempfile.TemporaryFile()
        env = {**os.environ, **more[0]} if more else None
        started.append((name, log, subprocess.Popen(args, cwd=cwd, env=env, stdout=log, stderr=subprocess.STDOUT)))
    failed = []
    for name, log, process in started:
        code = process.wait()
        log.seek(0)
        print("==", name, "exit", code, flush=True)
        print(log.read().decode("utf8", "replace"), flush=True)
        if code:
            failed.append(name)
    if failed:
        raise SystemExit("Failed: " + ", ".join(failed))


def song(ffmpeg, path, seconds, tone, title, artist, album, cover=None):
    """A quiet sine with tags and the player's own harbor sample as embedded cover art."""
    square = path.suffix == ".mp3"
    run(ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
        f"sine=frequency={tone}:sample_rate=44100:duration={seconds}",
        "-i", cover or ROOT / "docs/DSi-Music/images/photo-jpeg.png", "-map", "0:a", "-map", "1:v",
        "-af", "volume=0.01", "-ac", "2", "-disposition:v", "attached_pic",
        "-c:v", "mjpeg" if square else "png", "-metadata:s:v", "comment=Cover (front)",
        "-vf", "scale=384:384" if cover else ("crop=192:192:32:0" if square else "crop=256:192:0:0") + ",scale=iw*2:ih*2:flags=neighbor",
        "-metadata", "title=" + title, "-metadata", "artist=" + artist,
        "-metadata", "album=" + album, path)


def fixtures(ffmpeg, work):
    """track.mp3 and track.flac for the playback tests, gallery/ for the library captures."""
    for ext in ("mp3", "flac"):
        song(ffmpeg, work / ("track." + ext), 35, 809, "한여름의 기억", "BLUE HOUR", "Travel Diary 2008")
    # Use real inputs for the transfer and converter illustrations. The
    # demos live in the disposable work folder, outside the user's library.
    demo = work / "illustrations"
    demo.mkdir()
    (demo / "여행 일기.html").write_text(
        '<!doctype html><meta charset="utf-8"><title>여행 일기</title><h1>여행 일기</h1>'
        + ''.join(f'<p>{day}일, 바닷가에서 들은 라디오. 오늘은 배가 일찍 들어왔다.</p>'
                  for day in range(1, 15)), encoding="utf8")
    shutil.copyfile(ROOT / "docs/DSi-Music/images/photo-jpeg.png", demo / "저녁 항구.png")
    run(ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
        "testsrc2=size=320x240:rate=15:duration=8", "-c:v", "mpeg4", "-q:v", "4",
        demo / "여름 방학.mp4")
    (work / "gallery").mkdir()
    for name, title, artist, album, seconds, tone in GALLERY:
        # Distinct album artwork makes a wrong thumbnail or stale cache visible.
        themed = {"Night Bus": "metro", "창가의 오후": "soda", "8-Bit Holiday": "arcade"}.get(album)
        cover = None
        if themed:
            from desktop_assets import sleeve
            cover = work / (themed+".png")
            if not cover.exists():
                raw = sleeve((MUSIC / "themes" / themed / "theme.pak").read_bytes())[48:]
                pixels = work / (themed+".raw")
                pixels.write_bytes(raw)
                run(ffmpeg, "-loglevel","error","-f","rawvideo","-pixel_format","bgr555le",
                    "-video_size","96x96","-i",pixels,"-frames:v","1",cover)
        song(ffmpeg, work / "gallery" / name, seconds, tone, title, artist, album, cover)
    shutil.copyfile(work / "gallery" / GALLERY[0][0], demo / "여름의 시작.mp3")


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
        fixtures(ffmpeg, work)
        captured = MUSIC / "emulator-usb/music-monitor/test-stereo.s16"
        bridge = ["--fixture", captured] if captured.is_file() else []
        if bridge and (MUSIC / "emulator-usb/player-files.sha256").read_bytes() != (MUSIC / "player-files.sha256").read_bytes():
            raise SystemExit("Stale USB capture. Run workspace.py emulate-usb")
        # Run the same external converter layout in a disposable test directory.
        target = work / "app"
        run("dotnet", "build", tests / "ui", "-c", "Release", "-o", target)
        shutil.copytree(converter, target / "Converter")
        # The builds share source folders, so only the finished programs run together.
        for name in ("usb", "media", "engine", "drawer", "song", "sync"):
            run("dotnet", "build", tests / name, "-c", "Release", "-v", "quiet", "-nologo")
        program = ("dotnet", "run", "--no-build", "-c", "Release", "--project")
        samples = tests / "drawer/samples"
        together([
            ("usb", [*program, tests / "usb", "--", *bridge], work),
            ("media", [*program, tests / "media"], ROOT),
            ("engine", [*program, tests / "engine", "--", work], ROOT),
            ("ui", ["dotnet", target / "DesktopTests.dll", work / "shots", work, MUSIC / "dsi_music.nds"], ROOT),
            # The drawer: its files without a window, then its page in three parts.
            ("drawer files", [*program, tests / "drawer", "--", work, "-", samples], ROOT),
            *((f"drawer page {part}", ["dotnet", target / "DesktopTests.dll", work / "shots"], ROOT,
               {"DSI_DRAWER": str(samples), "DSI_PART": str(part)}) for part in (1, 2, 3)),
            # The song of this PC: its messages and rules, then its page.
            ("song", [*program, tests / "song"], ROOT),
            ("sync", [*program, tests / "sync", "--", work / "sync", ROOT / "player/tests/sync/cases"], ROOT),
            ("song page", ["dotnet", target / "DesktopTests.dll", work / "shots"], ROOT, {"DSI_SONG": "1"}),
        ])
        ids = (ROOT / "player/tools/themes.txt").read_text("ascii").splitlines()
        names = [name + suffix + ".png" for name in ids for suffix in ("", "-en")]
        shots = {name: digest(work / "shots" / name) for name in names}
        for name in [*names, *VIEWS]:
            shutil.copyfile(work / "shots" / name, output / name)
        # Theme views feed the gallery; the other views document the layouts,
        # scale steps, pointer drags, search and USB states for review.
        views = {name: digest(work / "shots" / name) for name in VIEWS}
        index = {"player": digest(MUSIC / "player-files.sha256"), "files": shots, "views": views}
        (output / "captures.json").write_text(json.dumps(index, sort_keys=True, indent=2) + "\n", "ascii")
        print("PC capture manifest", len(names), "theme views,", len(views), "other views", output)


if __name__ == "__main__":
    main()
