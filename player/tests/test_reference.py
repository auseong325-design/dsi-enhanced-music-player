"""Full-length decoder checks on the project's generated listening and stress set."""
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

root = Path(sys.argv[1]).resolve()
decoder = Path(__file__).resolve().parent / "build/decode_file"
songs = []
for folder in ("perf_tests", "listening_tests/flac", "listening_tests/mp3"):
    for item in (root / folder / "CRC32.txt").read_text().splitlines():
        _, name = item.split("  ", 1)
        if not re.fullmatch(r"[a-zA-Z0-9_-]+\.(mp3|flac)", name):
            raise ValueError(name)
        songs.append(root / folder / name)


def run(tool, *args):
    return subprocess.run([tool, *map(str,args)], check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, timeout=120).stdout


frames = lossless = seeks = outputs = 0
if len(songs) != 28:
    raise ValueError("Expected 8 performance, 10 FLAC and 10 MP3 listening tests")
with TemporaryDirectory() as folder:
    for song in songs:
        raw, target = Path(folder) / "sequential", Path(folder) / "segment"
        fields = dict(x.split("=") for x in run(decoder, "info", song).decode().splitlines()[0].split())
        run(decoder, "raw", song, raw)
        pcm = raw.read_bytes()
        step = int(fields["channels"])*4
        count = len(pcm)//step
        if not count or count != int(fields["frames"]) or len(pcm) % step:
            raise ValueError(f"{song.name} mismatched decoded length {count} {fields['frames']}")
        frames += count
        if song.suffix == ".flac":
            ref = run("ffmpeg", "-v","error", "-i", song, "-map","0:a:0", "-f","s32le", "-")
            if pcm != ref:
                raise ValueError(f"{song.name} lossless mismatch")
            lossless += count
        for pos in (1, count//3+47, count*9//10, count-588):
            run(decoder, "exact", song, pos, 10000, target)
            got = target.read_bytes()
            if not got or got != pcm[pos*step:(pos+10000)*step]:
                raise ValueError(f"{song.name} seek mismatch at {pos}")
            seeks += 1
        run(decoder, "resample", song, raw)
        if not raw.stat().st_size or raw.stat().st_size % 4:
            raise ValueError(f"{song.name} empty or misaligned output")
        outputs += raw.stat().st_size//4
        if int(fields["bits"]) <= 16:
            run(decoder, "resample16", song, target)
            if raw.read_bytes() != target.read_bytes():
                raise ValueError(f"{song.name} s16/Q31 mismatch")
        print(song.name, count, "PASS", flush=True)
print(f"Reference PASS   files={len(songs)} source_frames={frames} FLAC_vs_FFmpeg={lossless} "
      f"exact_seeks={seeks} output_frames={outputs}")
