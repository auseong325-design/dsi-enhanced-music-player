"""The ARM code of the MPEG-4 Part 2 decoder against its C code, all pixels."""
import concurrent.futures
import struct
import subprocess
import sys

Q = ["-c:v", "mpeg4", "-g", "15", "-q:v"]
# size, pictures, kind (movie_m4v.h), options
CASES = {
    "simple": ("176x144", 30, 0, Q + ["3"]),
    "fine": ("240x176", 20, 0, Q + ["1", "-bf", "2", "-flags", "+mv4"]),
    "quarter": ("256x192", 30, 0, Q + ["4", "-bf", "2", "-flags", "+mv4+qpel"]),
    "matrix": ("320x240", 30, 0, Q + ["3", "-bf", "2", "-mpeg_quant", "1", "-flags", "+aic"]),
    "fields": ("352x288", 20, 0, Q + ["4", "-bf", "1", "-flags", "+ildct+ilme"]),
    "packets": ("176x144", 30, 0, Q + ["6", "-ps", "300", "-data_partitioning", "1"]),
    "large": ("512x384", 12, 0, Q + ["4", "-bf", "2"]),
    "h263": ("352x288", 30, 1, ["-c:v", "h263", "-q:v", "4", "-g", "15"]),
    "divx3": ("320x240", 30, 2, ["-c:v", "msmpeg4", "-q:v", "4", "-g", "15"]),
}


def stream(case):
    size, pictures, kind, options = CASES[case]
    w, h = map(int, size.split("x"))
    data = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i", f"testsrc2=size={size}:rate=15",
                           "-frames:v", str(pictures), "-pix_fmt", "yuv420p", "-threads", "1", *options,
                           "-vf", "noise=alls=6:allf=t:all_seed=1", "-fflags", "+bitexact", "-f", "avi", "pipe:1"],
                          stdout=subprocess.PIPE, check=True).stdout
    form = data.index(b"strf") + 8
    head, = struct.unpack_from("<I", data, form - 4)
    pos, packets = data.index(b"movi") + 4, []
    while data[pos:pos+4] == b"00dc":
        n, = struct.unpack_from("<I", data, pos + 4)
        if n:
            packets.append(data[pos+8:pos+8+n])
        pos += 8 + n + (n & 1)
    extra = data[form+40:form+head]
    assert len(packets) >= pictures - 1
    return (struct.pack("<I", len(packets)) + struct.pack("<I", kind) + data[form+16:form+20]
            + struct.pack("<3I", w, h, len(extra)) + extra
            + b"".join(struct.pack("<I", len(p)) + p for p in packets) + struct.pack("<I", 0))


def main(prefix, qemu):
    def run(case):
        data = stream(case)
        host = subprocess.run([prefix + ".host"], input=data, stdout=subprocess.PIPE, timeout=90, check=True).stdout
        arm = subprocess.run([qemu, "-cpu", "arm926", prefix + ".elf"], input=data,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=90)
        assert arm.returncode == 0, (case, arm.returncode, arm.stderr)
        w, h = map(int, CASES[case][0].split("x"))
        assert len(host) >= (CASES[case][1] - 1) * w * h * 3 // 2, (case, len(host))
        first = next((i for i, (a, b) in enumerate(zip(host, arm.stdout)) if a != b), None)
        assert host == arm.stdout, (case, "first difference at", first, len(host), len(arm.stdout))
        return f"{case}: {len(host)} bytes equal, {arm.stderr.decode().strip()}"
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for line in pool.map(run, CASES):
            print(line)
    print(f"ARM MPEG-4 PASS: {len(CASES)} streams")


if __name__ == "__main__":
    main(*sys.argv[1:])
