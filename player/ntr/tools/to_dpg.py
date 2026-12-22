"""Convert a local movie to DS Music's 10 fps MPEG-1/MP2 profile with FFmpeg."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def pictures(path):
    # Keep incomplete picture headers between reads. An I picture is a
    # usable seek point even when no GOP header precedes it.
    tail = b""
    offset = 0
    count = 0
    table = bytearray()
    with path.open("rb") as video:
        while chunk := video.read(65536):
            chunk = tail + chunk
            i = 0
            while True:
                i = chunk.find(b"\x00\x00\x01\x00", i)
                if i < 0 or i+6 > len(chunk):
                    break
                if (chunk[i+5] >> 3) & 7 == 1:
                    table += struct.pack("<II", count, offset+i)
                count += 1
                i += 4
            tail = chunk[-5:]
            offset += len(chunk)-len(tail)
    if not 0 < count <= 1000000 or not table:
        raise ValueError("No usable MPEG-1 pictures or movie too long")
    return count, table


def convert(source, dest):
    if not source.is_file() or dest.exists():
        raise ValueError("Input must exist and output must be a new file")
    source = source.resolve()
    common = ["ffmpeg", "-nostdin", "-v", "error", "-i", str(source)]
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        tmp = Path(tmp)
        vid, aud = tmp/"v.m1v", tmp/"a.mp2"
        # MPEG-1 requires a standard rate. The DPG playback clock controls
        # actual presentation. Preserve aspect and handle silent sources.
        subprocess.run(common + ["-an", "-vf",
            "fps=10,scale=192:144:force_original_aspect_ratio=decrease:force_divisible_by=2,"
            "pad=192:144:(ow-iw)/2:(oh-ih)/2,setsar=1,settb=1/25,setpts=N",
            "-enc_time_base", "1:25", "-fps_mode", "passthrough", "-c:v", "mpeg1video", "-g", "10", "-bf", "0", "-q:v", "5",
            "-f", "mpeg1video", str(vid)], check=True)
        tracks = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "a:0",
            "-show_entries", "stream=index", "-of", "csv=p=0", str(source)]).strip()
        if tracks:
            subprocess.run(common + ["-map", "0:a:0", "-ac", "2", "-ar", "32000",
                            "-b:a", "112k", "-c:a", "mp2", "-f", "mp2", str(aud)], check=True)
        else:
            aud.touch()
        frames, index = pictures(vid)
        an, vn = aud.stat().st_size, vid.stat().st_size
        if an + vn + len(index) + 48 >= 2**31:
            raise ValueError("Split movies larger than 2 GiB")
        with dest.open("xb") as out:
            out.write(struct.pack("<4s11I", b"DPG3", frames, 10*256, 32000, 0, 48, an, 48+an,
                                  vn, 48+an+vn, len(index), 3))
            for part in (aud, vid):
                with part.open("rb") as src:
                    shutil.copyfileobj(src, out)
            out.write(index)
        print(dest, frames, "frames,", len(index)//8, "seek points")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path, nargs="?")
    args = parser.parse_args()
    convert(args.input, args.output or args.input.with_suffix(".dpg"))
