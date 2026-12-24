"""Files with the wrong extension, and streams in containers of others, are known by their first bytes."""
import shutil

import numpy as np

from common import WORK, check, decode, ff, snr, source

# Made with FFmpeg: extension, arguments
FILES = {
    "mp3": ["-c:a", "libmp3lame", "-b:a", "128k"], "mp2": ["-c:a", "mp2", "-b:a", "192k"],
    "aac": ["-c:a", "aac", "-b:a", "128k"], "m4a": ["-c:a", "aac", "-b:a", "128k"], "flac": ["-c:a", "flac"],
    "ogg": ["-c:a", "libvorbis"], "opus": ["-c:a", "libopus"], "wav": ["-c:a", "pcm_s16le"],
    "aiff": ["-c:a", "pcm_s16be"], "wma": ["-c:a", "wmav2", "-b:a", "128k"], "tta": ["-c:a", "tta"],
    "wv": ["-c:a", "wavpack"]}


def made(name, *args):
    folder = WORK / "names"
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / name
    if not path.exists():
        ff("-i", source(48000 if "opus" in name else 44100), *args, path)
    return path


def wrong(kind):
    def run():
        right = made(f"right.{kind}", *FILES[kind])
        pcm, good = decode(right)
        others = [e for e in ("mp3", "flac", "wav", "ogg", "m4a", "aac", "wma", "ape") if e != kind]
        for other in others:
            path = right.with_name(f"{kind}-as.{other}")
            shutil.copy(right, path)
            again, fields = decode(path)
            check(fields["codec"] == good["codec"], f"as .{other}: {fields['codec']} instead of {good['codec']}")
            check(np.array_equal(again, pcm), f"as .{other}: other samples")
        return f"{len(others)} names"
    return run


def mp3_in_wave():
    plain, path = made("inside.mp3", *FILES["mp3"]), made("inside.wav", *FILES["mp3"])
    a, b = decode(plain)[0], decode(path)[0]
    n = min(len(a), len(b)) - 5000
    # The WAVE file may keep the delay of the encoder
    best = max(snr(b[d:d + n - 3000], a[:n - 3000]) for d in (0, 529, 1105, 1152))
    check(best > 60, f"MP3 in WAVE: {best:.0f} dB")
    return f"{best:.0f} dB"


def cases():
    return [(f"{kind} with other names", wrong(kind)) for kind in FILES] + [("MP3 in WAVE", mp3_in_wave)]
