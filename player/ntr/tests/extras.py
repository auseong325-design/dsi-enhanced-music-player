"""Small original media for NTR tests. No game ROMs or commercial tracks."""
import struct
import subprocess
from pathlib import Path
from PIL import Image


def synth_files(sd):
    sd.mkdir(parents=True, exist_ok=True)
    # 32 samples, square wave. Retrigger every fourth row.
    wave = bytes([90]*16 + [166]*16)
    mod = bytearray(1084+1024)
    mod[:8] = b"Twilight"
    mod[42:50] = bytes.fromhex("0010 0040 0000 0010")
    mod[950] = 1
    mod[1080:1084] = b"M.K."
    for row in range(0, 64, 4):
        p = 1084 + row*16
        mod[p:p+4] = bytes.fromhex("01ac1000")
    (sd/"01 Dusk.mod").write_bytes(mod+wave)

    xm = bytearray(336)
    xm[:17] = b"Extended Module: "
    xm[17:21] = b"Dawn"
    xm[37] = 26
    struct.pack_into("<HI8H", xm, 58, 0x104, 276, 1, 0, 2, 1, 1, 1, 6, 125)
    notes = b"".join((bytes([49, 1, 0, 0, 0]) if i%4 == 0 else b"\x80") + b"\x80" for i in range(64))
    xm += struct.pack("<IBHH", 9, 0, 64, len(notes))+notes
    instr = bytearray(263)
    struct.pack_into("<I22sBHI", instr, 0, 263, b"Bell", 0, 1, 40)
    xm += instr + struct.pack("<IIIBbBBbB22s", 32, 0, 32, 64, 0, 1, 128, 0, 0, b"Sine")
    xm += bytes((v-(wave[i-1] if i else 0)) & 255 for i, v in enumerate(wave))
    (sd/"02 Dawn.xm").write_bytes(xm)

    s3m = bytearray(512)
    s3m[:4] = b"Noon"
    struct.pack_into("<BB2x6H4s4B", s3m, 28, 26, 16, 2, 1, 1, 0, 0x1320, 1, b"SCRM", 64, 6, 125, 64)
    s3m[64:96] = bytes([0, 8]+[255]*30)
    struct.pack_into("<BBHH", s3m, 96, 0, 255, 8, 13)
    s3m[128] = 1
    struct.pack_into("<HIII4BI", s3m, 142, 32, 32, 0, 32, 64, 0, 0, 1, 8363)
    s3m[204:208] = b"SCRS"
    pat = b"".join((bytes([32, 64, 1]) if i%4 == 0 else b"")+bytes(1) for i in range(64))
    s3m[208:210+len(pat)] = struct.pack("<H", 2+len(pat))+pat
    (sd/"03 Noon.s3m").write_bytes(s3m+wave)

    # NES square 1 and DMG NR1x. Tiny initializers with an empty play routine.
    nsf = bytearray(128)
    nsf[:8] = b"NESM\x1a\x01\x01\x01"
    code = bytes.fromhex("a9018d1540 a9bf8d0040 a9008d0140 a9fd8d0240 a9088d0340 60")
    struct.pack_into("<HHH", nsf, 8, 0x8000, 0x8000, 0x8000+len(code)-1)
    struct.pack_into("<H", nsf, 110, 16639)
    (sd/"04 Pixel.nsf").write_bytes(nsf+code+bytes(256))
    gbs = bytearray(112)
    gbs[:6] = b"GBS\x01\x01\x01"
    code = bytes.fromhex("3e80e026 3e77e024 3e11e025 3e80e011 3ef0e012 3ed6e013 3e86e014 c9")
    struct.pack_into("<HHHH", gbs, 6, 0x400, 0x400, 0x400+len(code)-1, 0xfffe)
    (sd/"05 Pocket.gbs").write_bytes(gbs+code+bytes(256))
    vgm = bytearray(64)
    code = bytes.fromhex("508e 500f 5090") + bytes([0x62])*480 + b"\x66"
    struct.pack_into("<4sIII", vgm, 0, b"Vgm ", 60+len(code), 0x150, 3579545)
    struct.pack_into("<I", vgm, 24, 8*44100)
    struct.pack_into("<I", vgm, 52, 12)
    (sd/"06 Coast.vgm").write_bytes(vgm+code)


def make_dpg(dest, video, audio, frames, fps, hz):
    header = struct.pack("<4s11I", b"DPG4", frames, round(fps*256), hz, 0, 48, len(audio),
                         48+len(audio), len(video), 0, 0, 3)
    dest.write_bytes(header+audio+video)


def cinema(sd):
    sd.mkdir(parents=True, exist_ok=True)
    def enc(*args):
        return subprocess.check_output(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", *args, "-"])
    video = enc("testsrc2=size=160x112:rate=25:duration=3", "-g", "6", "-bf", "0", "-f", "mpeg1video")
    audio = enc("sine=frequency=620:sample_rate=32000:duration=7.5", "-b:a", "96k", "-f", "mp2")
    make_dpg(sd/"01 Movie.dpg", video, audio, 75, 10, 32000)
    Image.new("RGB", (512, 320), (219, 92, 33)).save(sd/"02 Light.png")
    gif = [Image.new("RGB", (111, 92), c) for c in ("#2080f0", "#ff3311")]
    gif[0].save(sd/"03 Blink.gif", save_all=True, append_images=gif[1:], duration=600, loop=0)
