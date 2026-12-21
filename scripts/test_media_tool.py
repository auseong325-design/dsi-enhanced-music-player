"""Exercise the PC app's --convert, the packaged converter or the source CLI on synthetic inputs."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from prepare_media import VIDEO, ffmpeg_path

CASES = [
    ("H264.mp4", "libx264", "aac"), ("HEVC.mkv", "libx265", "ac3"),
    ("VP9.webm", "libvpx-vp9", "libopus"), ("VP8.webm", "libvpx", "libvorbis"),
    ("AV1.mkv", "libaom-av1", "aac"), ("Xvid.avi", "mpeg4", "libmp3lame"),
    ("MPEG1.mpg", "mpeg1video", "mp2"), ("MPEG2.ts", "mpeg2video", "mp2"),
    ("Camera.mov", "mjpeg", "pcm_s16le"), ("Old.wmv", "wmv2", "wmav2"),
    ("Flash.flv", "flv", "libmp3lame"), ("Mobile.3gp", "h263", "aac"),
    ("Movie.m4v", "libx264", "aac"), ("DVD.vob", "mpeg2video", "ac3"),
    ("Theora.ogv", "libtheora", "libvorbis"), ("무음.mp4", "libx264", None),
    ("Moonshell.dpg", "mpeg1video", "mp2"), ("Animation.gif", "gif", None),
    ("ProRes.mov", "prores_ks", "pcm_s16le"), ("Transport.m2ts", "libx264", "ac3"),
    ("Program.mpeg", "mpeg2video", "mp2"), ("Elementary2.m2v", "mpeg2video", None),
    ("Camcorder.mts", "libx264", "ac3"), ("Broadcast.mxf", "mpeg2video", "pcm_s16le"),
    ("Stream.asf", "wmv1", "wmav1"), ("Handset.3g2", "mpeg4", "aac"),
    ("Ogg.ogg", "libtheora", "libvorbis"), ("Real.rm", "rv10", "ac3"),
    ("RealVBR.rmvb", "rv20", "ac3"), ("FlashHD.f4v", "libx264", "aac"),
    ("Tape.dv", "dvvideo", "pcm_s16le"), ("DivX.divx", "mpeg4", "libmp3lame"),
    ("XvidTag.xvid", "mpeg4", "libmp3lame"), ("RawAVC.h264", "libx264", None),
    ("RawHEVC.h265", "libx265", None), ("RawVideo.hevc", "libx265", None),
    ("LowOverhead.av1", "libaom-av1", None), ("IVF.ivf", "libvpx-vp9", None),
    ("Uncompressed.y4m", "wrapped_avframe", None), ("Elementary1.m1v", "mpeg1video", None),
    ("Animated.apng", "apng", None), ("CameraAVC.264", "libx264", None),
    ("Unwrapped.avc", "libx264", None),
]

# A few historical suffixes have no unique default muxer in FFmpeg.
MUX = {"mts": "mpegts", "rmvb": "rm", "divx": "avi", "xvid": "avi", "av1": "obu",
       "h265": "hevc", "m1v": "mpeg1video", "m2v": "mpeg2video", "ogg": "ogv",
       "264": "h264", "avc": "h264"}


def samples(path, exe):
    for name, encoder, audio in CASES:
        ext = Path(name).suffix[1:]
        size = "720x576" if ext in ("dv", "mxf") else "176x144"
        args = [exe, "-nostdin", "-n", "-v", "error", "-f", "lavfi", "-i", f"testsrc2=s={size}:r=25:d=1.2"]
        if name.endswith(".dpg"):
            # The file header carries presentation rate independently of MPEG.
            video = subprocess.check_output([*args, "-c:v", encoder, "-f", "mpeg1video", "-"])
            sound = subprocess.check_output([exe, "-v", "error", "-f", "lavfi", "-i",
                            "sine=f=440:r=32000:d=2", "-ac", "2", "-b:a", "128k", "-f", "mp2", "-"])
            start = 52 + 98304
            header = struct.pack("<4s11I4s", b"DPG4", 30, 15*256, 32000, 2, start,
                                 len(sound), start+len(sound), len(video), 0, 0, 3, b"THM0")
            with (path / name).open("xb") as f:
                f.write(header + bytes(98304) + sound + video)
            continue
        if audio:
            args += ["-f", "lavfi", "-i", "sine=f=440:r=44100:d=1.2", "-c:a", audio]
        args += ["-c:v", encoder, "-threads:v", "2"]
        if name in ("Movie.m4v", "무음.mp4"):
            args += ["-profile:v", "baseline", "-bf", "0"]
        if encoder == "libx265":
            args += ["-x265-params", "log-level=error:pools=1"]
        if encoder == "libaom-av1":
            args += ["-cpu-used", "8"]
        if ext in MUX:
            args += ["-f", MUX[ext]]
        if ext in ("dv", "mxf"):
            args += ["-ar", "48000", "-ac", "2", "-pix_fmt", "yuv420p" if ext == "dv" else "yuv422p"]
        if ext in ("xvid", "divx"):
            args += ["-vtag", ext.upper()]
        if ext == "rmvb":
            args += ["-q:v", "6"]
        if ext == "apng":
            args += ["-pix_fmt", "rgba"]
        subprocess.run([*args, str(path / name)], check=True)


def check_avi(path, audio):
    data = path.read_bytes()
    assert data[:4] == b"RIFF" and len(data) == struct.unpack_from("<I", data, 4)[0]+8
    assert b"vidsMJPG" in data and b"idx1" in data
    assert (b"auds" in data) == bool(audio)
    rate = struct.unpack_from("<II", data, data.index(b"vids")+20)
    assert rate == (1, 15)
    assert data.count(b"\xff\xd8\xff") >= 15


def frame_hashes(src):
    # Compare compressed packets, not decoded RGB frames or file metadata.
    result = subprocess.check_output([ffmpeg_path(), "-v", "error", "-i", str(src),
                          "-map", "0:V:0", "-c:v", "copy", "-f", "framehash", "-"])
    return [row.split(b",")[5].strip() for row in result.splitlines() if row.startswith(b"0,")]


def check_keep(cmd, root):
    names = ["Movie.m4v", "VP8.webm", "Camera.mov", "무음.mp4"]
    out = root / "keep"
    invocation = [*cmd, "--no-pause", "--preset", "keep", "-o", out]
    subprocess.run([*invocation, *(root / f for f in names)], check=True)
    for name in names:
        target = out / (Path(name).stem + ".mkv")
        frames = frame_hashes(root / name)
        assert len(frames) == 30 and frame_hashes(target) == frames, name
        assert (b"A_AAC" in target.read_bytes()[:4096]) == (name != "무음.mp4")
    for name in ["HEVC.mkv", "H264.mp4", "VP9.webm", "Xvid.avi"]:
        assert subprocess.run([*invocation, root / name]).returncode != 0
        assert not (out / (Path(name).stem + ".mkv")).exists()
    print("Keep PASS: 120 compressed frames identical, 3 audio tracks and 1 silent, 4 rejected")


def test(cmd, root):
    folder = root / "DSi Media"
    sources = [root / name for name, _, _ in CASES]
    assert {p.suffix[1:] for p in sources} == set(VIDEO)
    before = [hashlib.sha256(f.read_bytes()).digest() for f in sources]
    subprocess.run([*cmd, "--no-pause", *map(str, sources)], check=True)
    for name, encoder, audio in CASES:
        check_avi(folder / (Path(name).stem + ".avi"), audio)
    target = folder / "H264.avi"
    old = target.read_bytes()
    assert subprocess.run([*cmd, "--no-pause", str(sources[0])]).returncode != 0
    assert target.read_bytes() == old
    check_keep(cmd, root)
    assert before == [hashlib.sha256(f.read_bytes()).digest() for f in sources]
    # Test long-GOP outputs with out-of-band codec headers.
    for preset, suffix, tags in (("pocket", "mp4", [b"avc1", b"avcC", b"mp4a"]),
                                  ("mp4", "mp4", [b"avc1", b"avcC", b"mp4a"])):
        out = root / preset
        subprocess.run([*cmd, "--no-pause", "--preset", preset, "-o", out, sources[0]], check=True)
        result = (out / ("H264." + suffix)).read_bytes()
        assert all(tag in result for tag in tags)
    print(f"Input matrix PASS: {len(CASES)} movies, {len(VIDEO)} suffixes, original bytes and existing output preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    target = parser.add_mutually_exclusive_group()
    target.add_argument("--exe", type=Path, help="standalone converter EXE")
    # The integrated PC app takes the same options after --convert
    # (tools/desktop/ConvertCommand.cs) and runs its embedded engine.
    target.add_argument("--desktop", type=Path, help="DSi-Music.exe; runs DSi-Music.exe --convert")
    parser.add_argument("--fixtures", type=Path)
    opts = parser.parse_args()
    if opts.desktop:
        command = [str(opts.desktop.resolve(strict=True)), "--convert"]
    elif opts.exe:
        command = [str(opts.exe.resolve())]
    else:
        command = [sys.executable, str(Path(__file__).with_name("prepare_media.py"))]
    with tempfile.TemporaryDirectory() as scratch:
        root = opts.fixtures or Path(scratch)
        root.mkdir(exist_ok=True)
        samples(root, ffmpeg_path())
        test(command, root)
