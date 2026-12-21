"""Compare ARM9 VP8 output to FFmpeg and Opus PCM to portable fixed point."""
import struct
import subprocess
import sys

import numpy as np


def ffmpeg(*args, data=None):
    return subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-xerror",
                           *args, "pipe:1"], input=data, stdout=subprocess.PIPE, check=True).stdout


def video(width, height, pattern):
    encoded = ffmpeg("-f", "lavfi", "-i", f"{pattern}=size={width}x{height}:rate=12:duration=3",
                     "-c:v", "libvpx", "-b:v", "200k", "-g", "12", "-auto-alt-ref", "0",
                     "-pix_fmt", "yuv420p", "-threads", "1", "-f", "ivf")
    assert encoded[:4] == b"DKIF" and encoded[8:12] == b"VP80"
    packets = []
    pos = 32
    while pos < len(encoded):
        length, = struct.unpack_from("<I", encoded, pos)
        pos += 12
        packets.append(encoded[pos:pos+length])
        pos += length
    assert pos == len(encoded) and len(packets) == 36
    # Explicitly select FFmpeg's independent decoder, not the C library in the ROM.
    decoded = ffmpeg("-c:v", "vp8", "-f", "ivf", "-i", "pipe:0", "-fps_mode", "passthrough",
                     "-pix_fmt", "yuv420p", "-f", "rawvideo", data=encoded)
    area = width * height
    planes = np.frombuffer(decoded, "u1").reshape(len(packets), area * 3 // 2).astype(np.int32)
    y = planes[:, :area].reshape(-1, height, width) - 16
    uv = planes[:, area:].reshape(-1, 2, height//2, width//2) - 128
    u, v = (uv[:, i].repeat(2, 1).repeat(2, 2) for i in (0, 1))

    def channel(diff):
        return np.clip((298*y + diff + 128) >> 11, 0, 31)

    rgb = 0x8000 | channel(409*v) | (channel(-100*u - 208*v) << 5) | (channel(516*u) << 10)
    return packets, rgb.astype("<u2").tobytes()


def audio(channels, ms, bitrate):
    tone = "0.25*sin(2*PI*733*t)" + ("|0.18*sin(2*PI*1169*t)" if channels == 2 else "")
    ogg = ffmpeg("-f", "lavfi", "-i", f"aevalsrc={tone}:s=48000:d=1",
                 "-c:a", "libopus", "-b:a", bitrate, "-frame_duration", str(ms), "-f", "opus")
    packets = []
    pos = 0
    packet = bytearray()
    while pos < len(ogg):
        assert ogg[pos:pos+4] == b"OggS"
        segments = ogg[pos+26]
        sizes = ogg[pos+27:pos+27+segments]
        pos += 27+segments
        for size in sizes:
            packet.extend(ogg[pos:pos+size])
            pos += size
            if size != 255:
                packets.append(bytes(packet))
                packet.clear()
    assert pos == len(ogg) and not packet and len(packets) >= 2+1000//ms
    assert packets[0][:8] == b"OpusHead" and packets[1][:8] == b"OpusTags"
    return packets[2:]


def block(kind, a, b, packets):
    return (struct.pack("<4I", kind, a, b, len(packets))
            + b"".join(struct.pack("<I", len(p)) + p for p in packets))


def main(prefix, qemu):
    stream, video_ref = bytearray(), bytearray()
    frames = pcm = 0
    for w, h, source in [(160, 120, "testsrc2"), (242, 182, "testsrc2"),
                         (256, 192, "testsrc"), (90, 156, "testsrc2")]:
        packets, reference = video(w, h, source)
        stream.extend(block(1, w, h, packets))
        video_ref.extend(reference)
        frames += len(packets)
    for channels, ms, bitrate in [(1, 20, "16k"), (2, 20, "96k"), (2, 10, "64k"), (1, 5, "48k")]:
        packets = audio(channels, ms, bitrate)
        stream.extend(block(2, channels, ms*48, packets))
        pcm += len(packets)*ms*48*channels*2
    stream.extend(struct.pack("<I", 0))
    host = subprocess.check_output([prefix+".host"], input=stream, timeout=45)
    arm = subprocess.check_output([qemu, "-cpu", "arm926", prefix+".elf"], input=stream, timeout=90)
    assert len(host) == len(arm) == len(video_ref) + pcm
    assert host[:len(video_ref)] == video_ref, "portable VP8 and FFmpeg differ"
    assert arm[:len(video_ref)] == video_ref, "ARM9 VP8 and FFmpeg differ"
    assert arm[len(video_ref):] == host[len(video_ref):], "ARM9 and portable Opus differ"
    assert max(arm[len(video_ref):]) > 0
    print("ARM Q15 PASS: boundary and random complex products")
    print(f"ARM movies PASS: {frames} VP8 frames ({len(video_ref)} RGB555 bytes) match FFmpeg, "
          f"{pcm} Opus PCM bytes match portable decoder")


if __name__ == "__main__":
    main(*sys.argv[1:])
