"""Validate the actual CSV and optional read report created by test_ui."""
from pathlib import Path
import sys
import csv

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from analyze_log import parse, analyze, HEADER

folder = Path(__file__).resolve().parent / "build" / "diagnostics"
data = (folder / "Play-0001.csv").read_bytes()
read = (folder / "Read-0001.txt").read_text(encoding="ascii")
assert data.count(b"\r\n") == 181
assert all(token not in data + read.encode() for token in (b"01.mp3", b"fat:/", b"sd:/", b"Music/"))
assert read.startswith("DSi Music ") and read.count("  OK") == 4 and "no PC CRC" in read
assert "Save report" not in read
rows = parse(data)
info = analyze(rows)
assert len(rows) == 180 and info["sampled_ms"] == 180000
assert info["window_min_frames"] == 19977 and info["window_max_ui_us"] == 10000
assert [r["window_ui_us"] for r in rows] == [10000, 5000] * 90
legacy = b"".join(b",".join(line.split(b",")[:-2]) + b"\r\n" for line in data.splitlines())
old = analyze(parse(legacy))
assert old["window_min_frames"] is None and old["window_max_ui_us"] is None
assert old["max_us"] == info["max_us"] and old["fifo_min_frames"] == info["fifo_min_frames"]
assert [r["draw_permille"] for r in rows] == list(range(17, 197))
assert info["sources"] == ["fat"] and info["codecs"] == ["mp3"]
assert info["max_us"] == {"io": 100000, "decode": 125000, "ui": 20000}
assert info["counters"]["underruns"] == {"first": 2, "last": 2, "increase": 0}
assert info["min_stack_bytes"] == 8192 and info["fifo_min_frames"] == 10240
assert all(r["out_frames"] == 2026 and r["rate_hz"] == 44100 and r["top_view"] == 2 for r in rows)
header, first, second = data.decode().splitlines()[:3]


def line(text, **changes):
    row = dict(zip(HEADER, text.split(",")))
    row.update(changes)
    return ",".join(str(row[k]) for k in HEADER)


def sample(*lines):
    return ("\r\n".join((header, *lines)) + "\r\n").encode()


# No measurement, timer rollover, 16-bit and 32-bit counter rollover.
a = line(first, interval_min_frames="", elapsed_ms=(1 << 32)-1000, late=65534, clipped=4294967295)
b = line(second, interval_min_frames="", elapsed_ms=0, late=1, clipped=0)
wrapped = analyze(parse(sample(a,b)))
assert wrapped["fifo_min_ms"] is None
assert wrapped["counters"]["late"]["increase"] == 3 and wrapped["counters"]["clipped"]["increase"] == 1
assert parse(sample(line(first,window_min_frames="")))[0]["window_min_frames"] is None
assert analyze(parse(sample(line(first,window_min_frames=0))))["window_min_frames"] == 0
for bad in (sample(line(first,window_min_frames=65536)), sample(line(first,window_ui_us=-1)), b"", sample(), sample(first,first), data + sample(first), data[:-20], sample(first + ","),
            sample(line(first,version="=cmd")), sample(line(first,visible=2)), sample(line(first,io_errors=-1)),
            sample(line(first,fifo_frames=65536)), sample(line(first,stack_free_bytes=1 << 32)),
            sample(line(first,interval_min_frames=65536)), sample(first,line(second,build="usb"))):
    try:
        parse(bad)
    except (ValueError, csv.Error):
        continue
    raise AssertionError("accepted malformed playback log")
print("Diagnostics PASS: 180 windows, chronology, privacy, reports, counters, rollover, both CSV formats, 15 rejects")
