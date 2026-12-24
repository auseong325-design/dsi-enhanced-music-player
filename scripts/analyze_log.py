"""Read local DSi Fliptune playback logs. No device commands or changes to the card."""
import argparse
import csv
import io
import json
import re
from pathlib import Path

LEGACY_HEADER = """version build source codec elapsed_ms window_ms interval rate_hz bits channels state
top_view visible economy requested_kib auto attenuation_db eq replaygain
fifo_frames interval_min_frames out_frames underruns late queue_bytes bad_frames
io_errors clipped interval_io_us interval_decode_us interval_ui_us stack_free_bytes
decode_permille resample_permille irq_permille draw_permille""".split()
HEADER = LEGACY_HEADER + ["window_min_frames", "window_ui_us"]
COUNTERS = {"underruns": 16, "late": 16, "bad_frames": 32, "io_errors": 32, "clipped": 32}
MASK = (1 << 32) - 1
CHOICES = {
    "build": ("spu", "usb", "teak", "wifi", "unified"), "source": ("sd", "fat", "none"),
    "state": range(3), "top_view": range(4), "visible": range(2), "economy": range(2),
    "requested_kib": (16, 32, 64, 128), "auto": range(2), "attenuation_db": range(42),
    "eq": range(2), "replaygain": range(3), "channels": range(3), "bits": range(33),
    "out_frames": range(65536), "fifo_frames": range(65536), "underruns": range(65536), "late": range(65536),
}


def parse(data):
    if len(data) > 128 * 1024:
        raise ValueError("기록 파일 크기 초과")
    reader = csv.reader(io.StringIO(data.decode("ascii")), strict=True)
    columns = next(reader, None)
    if columns not in (HEADER, LEGACY_HEADER):
        raise ValueError("지원하는 재생 기록 형식이 아닙니다")
    rows = []
    for line, fields in enumerate(reader, 2):
        if len(fields) != len(columns) or len(rows) >= 180:
            raise ValueError(f"{line}행 길이 또는 행 수 오류")
        row = dict(zip(columns, fields))
        if columns == LEGACY_HEADER:
            row.update(window_min_frames=None, window_ui_us=None)
        if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-(?:dev|alpha)(?:\.[0-9]+)?)?", row["version"]):
            raise ValueError(f"{line}행 버전 오류")
        for k in columns[4:]:
            if k in ("interval_min_frames", "window_min_frames") and row[k] == "":
                row[k] = None
                continue
            if not re.fullmatch("[0-9]{1,10}", row[k]) or int(row[k]) > MASK:
                raise ValueError(f"{line}행 숫자 오류 ({k})")
            row[k] = int(row[k])
        if not re.fullmatch("[a-z0-9 .+-]{1,7}", row["codec"]):
            raise ValueError(f"{line}행 범위 오류 (codec)")
        for k, choices in CHOICES.items():
            if row[k] not in choices:
                raise ValueError(f"{line}행 범위 오류 ({k})")
        if (max(row["interval_min_frames"] or 0, row["window_min_frames"] or 0) > 65535
                or not 0 < row["window_ms"] <= 129000):
            raise ValueError(f"{line}행 측정 범위 오류")
        if rows:
            prev = rows[-1]
            distance = (row["elapsed_ms"] - prev["elapsed_ms"]) & MASK
            if (row["version"] != prev["version"] or row["build"] != prev["build"]
                    or distance < row["window_ms"]):
                raise ValueError(f"{line}행 빌드 또는 시간 순서 오류")
        rows.append(row)
    if not rows:
        raise ValueError("비어 있는 재생 기록")
    return rows


def display_windows(rows):
    """Fixed steady-state windows for the emulator's 24/96 screen power test only."""
    # (start, end, economy, either display on). Exclude input and transitions.
    groups = []
    for start, end, economy, visible in [(12,25,0,1), (31,44,1,1), (65,77,1,1), (81,90,1,0)]:
        block = [r for r in rows if r["elapsed_ms"] - r["window_ms"] >= start * 1000
                 and r["elapsed_ms"] <= end * 1000]
        if len(block) < end - start - 2 or not all(
                r["codec"] == "flac" and r["rate_hz"] == 96000 and r["bits"] == 24 and
                r["eq"] == r["state"] == 1 and r["top_view"] == 3 and
                r["economy"] == economy and r["visible"] == visible and
                r["window_ui_us"] is not None and r["draw_permille"] <= 1000
                for r in block):
            raise ValueError(f"Invalid emulator display sample at {start}..{end} s")
        groups.append(block)
    return groups


def analyze(rows):
    def maximum(k):
        return max(r[k] for r in rows)

    # Counters include data from before the first retained window. Separate
    # those totals from increments we can attribute to this sample range.
    counters = {}
    for name, bits in COUNTERS.items():
        changes = [(b[name] - a[name]) % (1 << bits) for a, b in zip(rows, rows[1:])]
        counters[name] = {"first": rows[0][name], "last": rows[-1][name], "increase": sum(changes)}
    low = min((r["interval_min_frames"] for r in rows if r["interval_min_frames"] is not None),
              default=None)
    window_low = min((r["window_min_frames"] for r in rows if r["window_min_frames"] is not None),
                     default=None)
    window_peak = max((r["window_ui_us"] for r in rows if r["window_ui_us"] is not None), default=None)
    peaks = {k: maximum("interval_" + k + "_us") for k in ("io", "decode", "ui")}
    cpu = {k: maximum(k + "_permille") / 10 for k in ("decode", "resample", "irq", "draw")}
    return {
        "version": rows[0]["version"], "build": rows[0]["build"],
        "windows": len(rows), "sampled_ms": sum(r["window_ms"] for r in rows),
        "sources": sorted(set(r["source"] for r in rows) - {"none"}),
        "codecs": sorted(set(r["codec"] for r in rows) - {"none"}),
        "requested_kib": sorted(set(r["requested_kib"] for r in rows)),
        "intervals_seen": len(set(r["interval"] for r in rows)),
        "fifo_min_frames": low, "fifo_min_ms": round(low * 1000 / 47605, 2) if low is not None else None,
        "window_min_frames": window_low, "window_max_ui_us": window_peak,
        "max_us": peaks, "max_cpu_percent": cpu, "min_stack_bytes": min(r["stack_free_bytes"] for r in rows),
        "max_queue_bytes": maximum("queue_bytes"), "counters": counters,
    }


def report(info):
    print(f"DSi Fliptune {info['version']} ({info['build']})   {info['windows']}회 측정   "
          f"{info['sampled_ms'] / 1000:g}초   {', '.join(info['sources'])}   {', '.join(info['codecs'])}")
    fifo = "미측정" if info["fifo_min_ms"] is None else f"{info['fifo_min_ms']} ms"
    print(f"FIFO 최저 {fifo}   스택 최소 여유 {info['min_stack_bytes']} B   "
          f"대기열 최대 {info['max_queue_bytes']} B")
    if info["window_max_ui_us"] is not None:
        low = info["window_min_frames"]
        label = f"{low}프레임" if low is not None else "미측정"
        print(f"저장된 구간 안의 최저 FIFO {label}   최장 화면 갱신 {info['window_max_ui_us']} µs")
    print("재생 구간의 최장 시간  " + "  ".join(f"{k} {v} µs" for k, v in info["max_us"].items()))
    print("구간별 최고 비율  " + "  ".join(f"{k} {v:.1f}%" for k, v in info["max_cpu_percent"].items()))
    print("누계 항목          첫 값     끝 값     기록 중 증가")
    for name, v in info["counters"].items():
        print(f"{name:14} {v['first']:9} {v['last']:9} {v['increase']:12}")


def main():
    p = argparse.ArgumentParser(description="DSi Fliptune 재생 진단 CSV 요약")
    p.add_argument("files", nargs="+", type=Path)
    p.add_argument("--json", action="store_true")
    args = p.parse_args()
    results = []
    for path in args.files:
        try:
            with path.open("rb") as f:
                rows = parse(f.read(128 * 1024 + 1))
            results.append(analyze(rows))
        except (csv.Error, OSError, ValueError) as exc:
            p.error(f"{path.name} — {exc}")
        if not args.json:
            print(path.name)
            report(results[-1])
    if args.json:
        print(json.dumps(results, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
