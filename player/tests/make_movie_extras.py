#!/usr/bin/env python3
"""Make short synthetic movies for the direct video playback extension tests.

Usage: python3 make_movie_extras.py OUTPUT_DIR

OUTPUT_DIR must be missing or empty. Every clip is two seconds of the
ffmpeg testsrc2 pattern, and every sounding clip carries a separate 601 Hz
mono 32 kHz tone. ffmpeg and ffprobe run from PATH; on Windows they run
through WSL. Each result is probed for codec, size and frame count, and the
script exits non-zero when a clip does not match what was asked for.

The vfr.* clips drop three separate source pictures (VFR_DROP) and keep the
remaining timestamps, so each has 21 pictures with three two-period gaps,
no B-frames and no composition offsets. Their check also probes every video
packet for strictly increasing pts and dts and the exact gap positions.
"""

import json
import os
import subprocess
import sys

SECONDS = 2
TONE = "sine=frequency=601:sample_rate=32000:duration=%d" % SECONDS

H264_BASE = [
    "-c:v", "libx264", "-profile:v", "baseline", "-pix_fmt", "yuv420p",
    "-g", "12", "-keyint_min", "12", "-sc_threshold", "0",
    "-bf", "0", "-refs", "1", "-coder", "0",
]
AAC = ["-c:a", "aac", "-b:a", "48k"]
MP2 = ["-c:a", "mp2", "-b:a", "64k"]
MP3 = ["-c:a", "libmp3lame", "-b:a", "48k"]


def mpeg2(profile, bframes):
    return ["-c:v", "mpeg2video", "-profile:v", str(profile), "-level:v", "8",
            "-pix_fmt", "yuv420p", "-g", "12", "-bf", str(bframes),
            "-b:v", "600k"]


def mpeg4(bframes, flags, tag):
    return ["-c:v", "mpeg4", "-pix_fmt", "yuv420p", "-g", "12",
            "-bf", str(bframes), "-flags", flags, "-q:v", "4", "-vtag", tag]


MPEG1 = ["-c:v", "mpeg1video", "-pix_fmt", "yuv420p", "-g", "12", "-bf", "0",
         "-b:v", "500k"]

# name, (width, height), fps, sound, codec args, format args, expectation
# expectation: video codec, optional profile word, audio codec or None.
CLIPS = [
    ("aud.h264", (160, 120), 12, False, H264_BASE + ["-x264-params", "aud=1"],
     ["-f", "h264"], ("h264", "Baseline", None)),
    ("noaud.h264", (160, 120), 12, False, H264_BASE + ["-x264-params", "aud=0"],
     ["-f", "h264"], ("h264", "Baseline", None)),
    ("avc_aac.ts", (160, 120), 12, True, H264_BASE + AAC,
     ["-f", "mpegts"], ("h264", "Baseline", "aac")),
    ("avc_aac.m2ts", (160, 120), 12, True, H264_BASE + AAC,
     ["-f", "mpegts", "-mpegts_m2ts_mode", "1"], ("h264", "Baseline", "aac")),
    ("avc_mp3.mts", (160, 120), 12, True, H264_BASE + MP3,
     ["-f", "mpegts"], ("h264", "Baseline", "mp3")),
    ("m1v_mp2.ts", (160, 120), 25, True, MPEG1 + MP2,
     ["-f", "mpegts"], ("mpeg1video", None, "mp2")),
    ("m2s.m2v", (160, 120), 25, False, mpeg2(5, 0),
     ["-f", "mpeg2video"], ("mpeg2video", "Simple", None)),
    ("m2s.mpg", (160, 120), 25, True, mpeg2(5, 0) + MP2,
     ["-f", "vob"], ("mpeg2video", "Simple", "mp2")),
    ("m2m.m2v", (160, 120), 25, False, mpeg2(4, 0),
     ["-f", "mpeg2video"], ("mpeg2video", "Main", None)),
    ("m2m.mpg", (160, 120), 25, True, mpeg2(4, 0) + MP2,
     ["-f", "vob"], ("mpeg2video", "Main", "mp2")),
    ("m2mb.m2v", (160, 120), 25, False, mpeg2(4, 2),
     ["-f", "mpeg2video"], ("mpeg2video", "Main", None)),
    ("m2mb.mpg", (160, 120), 25, True, mpeg2(4, 2) + MP2,
     ["-f", "vob"], ("mpeg2video", "Main", "mp2")),
    ("mjpg_pcm.avi", (480, 272), 12, True,
     ["-c:v", "mjpeg", "-pix_fmt", "yuvj420p", "-q:v", "5",
      "-c:a", "pcm_s16le"],
     ["-f", "avi"], ("mjpeg", None, "pcm_s16le")),
    ("wide_aac.mp4", (480, 272), 12, True, H264_BASE + AAC,
     ["-f", "mp4", "-movflags", "+faststart"], ("h264", "Baseline", "aac")),
    ("mp4v_mp3.avi", (480, 272), 12, True,
     ["-c:v", "mpeg4", "-pix_fmt", "yuv420p", "-g", "12", "-bf", "0",
      "-q:v", "5", "-vtag", "XVID"] + MP3,
     ["-f", "avi"], ("mpeg4", None, "mp3")),
    ("asp_mp3.avi", (160, 120), 25, True, mpeg4(2, "+mv4+qpel", "DX50") + MP3,
     ["-f", "avi"], ("mpeg4", "Advanced", "mp3")),
    ("mp4v_aac.mp4", (160, 120), 25, True, mpeg4(2, "+mv4", "mp4v") + AAC,
     ["-f", "mp4"], ("mpeg4", "Advanced", "aac")),
    ("div3_mp3.avi", (160, 120), 25, True,
     ["-c:v", "msmpeg4", "-pix_fmt", "yuv420p", "-g", "12", "-q:v", "4"] + MP3,
     ["-f", "avi"], ("msmpeg4v3", None, "mp3")),
    ("h263_aac.3gp", (176, 144), 15, True,
     ["-c:v", "h263", "-pix_fmt", "yuv420p", "-g", "15", "-q:v", "5"] + AAC,
     ["-f", "3gp"], ("h263", None, "aac")),
    ("avc_ac3.mp4", (160, 120), 12, True,
     H264_BASE + ["-c:a", "ac3", "-b:a", "64k"],
     ["-f", "mp4"], ("h264", "Baseline", "ac3")),
    ("avc_vorb.mkv", (160, 120), 12, True,
     H264_BASE + ["-c:a", "libvorbis", "-q:a", "2"],
     ["-f", "matroska"], ("h264", "Baseline", "vorbis")),
    ("hd_high.mp4", (1280, 720), 12, True,
     ["-c:v", "libx264", "-profile:v", "high", "-pix_fmt", "yuv420p",
      "-g", "12", "-bf", "2", "-refs", "3", "-coder", "1",
      "-preset", "veryfast"] + AAC,
     ["-f", "mp4"], ("h264", "High", "aac")),
    ("raw420.y4m", (160, 120), 12, False, ["-pix_fmt", "yuv420p"],
     ["-f", "yuv4mpegpipe"], ("rawvideo", None, None)),
    ("vp8vorb.webm", (160, 120), 12, True,
     ["-c:v", "libvpx", "-b:v", "200k", "-g", "12", "-auto-alt-ref", "0",
      "-c:a", "libvorbis", "-q:a", "2"],
     ["-f", "webm"], ("vp8", None, "vorbis")),
    ("vp8opus.webm", (160, 120), 12, True,
     ["-c:v", "libvpx", "-b:v", "200k", "-g", "12", "-auto-alt-ref", "0",
      "-c:a", "libopus", "-ar", "48000", "-b:a", "64k"],
     ["-f", "webm"], ("vp8", None, "opus")),
    ("vp8.ivf", (160, 120), 12, False,
     ["-c:v", "libvpx", "-b:v", "200k", "-g", "12", "-auto-alt-ref", "0"],
     ["-f", "ivf"], ("vp8", None, None)),
    ("vp8.webm", (160, 120), 12, False,
     ["-c:v", "libvpx", "-b:v", "200k", "-g", "12", "-auto-alt-ref", "0"],
     ["-f", "webm"], ("vp8", None, None)),
    ("vfr.mp4", (160, 120), 12, True, H264_BASE + AAC,
     ["-f", "mp4"], ("h264", "Baseline", "aac")),
    ("vfr.mkv", (160, 120), 12, True, H264_BASE + AAC,
     ["-f", "matroska"], ("h264", "Baseline", "aac")),
    ("vfr.flv", (160, 120), 12, True, H264_BASE + AAC,
     ["-f", "flv"], ("h264", "Baseline", "aac")),
]

# Source picture numbers removed from the vfr.* clips: none is the first or
# the last and no two are adjacent, so each leaves one two-period gap.
VFR_DROP = (5, 11, 17)


def is_vfr(name):
    return name.startswith("vfr.")


def tool(name):
    if os.name == "nt":
        return ["wsl", "-e", name]
    return [name]


def tool_path(path):
    if os.name != "nt":
        return path
    out = subprocess.run(["wsl", "-e", "wslpath", "-a", path.replace("\\", "/")],
                         check=True, capture_output=True, text=True)
    return out.stdout.strip()


def make(out_dir, clip):
    name, (w, h), fps, sound, codec, fmt, _ = clip
    cmd = tool("ffmpeg") + ["-hide_banner", "-nostdin", "-loglevel", "error",
                            "-n", "-f", "lavfi", "-i",
                            "testsrc2=size=%dx%d:rate=%d:duration=%d"
                            % (w, h, fps, SECONDS)]
    if sound:
        cmd += ["-f", "lavfi", "-i", TONE, "-map", "0:v", "-map", "1:a",
                "-ac", "1", "-ar", "32000"]
    else:
        cmd += ["-map", "0:v", "-an"]
    if is_vfr(name):
        keep = "+".join("eq(n,%d)" % n for n in VFR_DROP)
        cmd += ["-vf", "select='not(%s)'" % keep, "-fps_mode", "passthrough"]
    cmd += codec + ["-t", str(SECONDS), "-map_metadata", "-1",
                    "-fflags", "+bitexact"] + fmt
    cmd.append(tool_path(os.path.join(out_dir, name)))
    subprocess.run(cmd, check=True)


def probe(path):
    cmd = tool("ffprobe") + ["-v", "error", "-count_frames",
                             "-show_entries",
                             "stream=codec_type,codec_name,profile,width,"
                             "height,nb_read_frames,sample_rate,channels",
                             "-of", "json", tool_path(path)]
    out = subprocess.run(cmd, check=True, capture_output=True, text=True)
    return json.loads(out.stdout).get("streams", [])


def mp4_has_ctts(path):
    with open(path, "rb") as f:
        data = f.read()
    pos = 0
    while pos + 8 <= len(data):
        size = int.from_bytes(data[pos:pos + 4], "big")
        kind = data[pos + 4:pos + 8]
        if size == 1:
            size = int.from_bytes(data[pos + 8:pos + 16], "big")
        elif size == 0:
            size = len(data) - pos
        if size < 8:
            break
        if kind == b"moov":
            return b"ctts" in data[pos:pos + size]
        pos += size
    return True  # no moov: treat as failure


def vfr_problems(path, fps):
    """Check the video packet timeline of a vfr.* clip."""
    cmd = tool("ffprobe") + ["-v", "error", "-select_streams", "v:0",
                             "-show_entries", "packet=pts_time,dts_time",
                             "-of", "json", tool_path(path)]
    out = subprocess.run(cmd, check=True, capture_output=True, text=True)
    packets = json.loads(out.stdout).get("packets", [])
    problems = []
    try:
        pts = [float(p["pts_time"]) for p in packets]
        dts = [float(p["dts_time"]) for p in packets]
    except (KeyError, ValueError):
        return ["packet without pts or dts"]
    if len(pts) != fps * SECONDS - len(VFR_DROP):
        problems.append("packets %d" % len(pts))
    if pts != dts:
        problems.append("pts differs from dts")
    steps = [b - a for a, b in zip(pts, pts[1:])]
    if any(d <= 0 for d in steps) or any(
            b <= a for a, b in zip(dts, dts[1:])):
        problems.append("timestamps not strictly increasing")
    wanted = [n - i for i, n in enumerate(VFR_DROP)]  # index after each gap
    gaps = []
    for i, d in enumerate(steps):
        periods = d * fps
        k = round(periods)
        if k not in (1, 2) or abs(periods - k) > 0.05:
            problems.append("step %d is %.4f s" % (i + 1, d))
        elif k == 2:
            gaps.append(i + 1)
    if gaps != wanted:
        problems.append("gaps after %s, wanted %s" % (gaps, wanted))
    if path.endswith(".mp4") and mp4_has_ctts(path):
        problems.append("ctts present")
    return problems


def check(out_dir, clip):
    name, (w, h), fps, _, _, _, (vcodec, profile, acodec) = clip
    path = os.path.join(out_dir, name)
    streams = probe(path)
    video = [s for s in streams if s.get("codec_type") == "video"]
    audio = [s for s in streams if s.get("codec_type") == "audio"]
    problems = []
    if len(video) != 1:
        problems.append("video streams %d" % len(video))
        v = {}
    else:
        v = video[0]
    frames = int(v.get("nb_read_frames") or 0)
    if v.get("codec_name") != vcodec:
        problems.append("video %s" % v.get("codec_name"))
    if profile and profile not in (v.get("profile") or ""):
        problems.append("profile %s" % v.get("profile"))
    if (v.get("width"), v.get("height")) != (w, h):
        problems.append("size %sx%s" % (v.get("width"), v.get("height")))
    if is_vfr(name):
        if frames != fps * SECONDS - len(VFR_DROP):
            problems.append("frames %d" % frames)
        problems += vfr_problems(path, fps)
    elif abs(frames - fps * SECONDS) > 1:
        problems.append("frames %d" % frames)
    if acodec is None:
        if audio:
            problems.append("unexpected audio")
        sound = "-"
    elif len(audio) != 1 or audio[0].get("codec_name") != acodec:
        problems.append("audio %s" % [a.get("codec_name") for a in audio])
        sound = "?"
    else:
        a = audio[0]
        sound = "%s %sHz %sch" % (a.get("codec_name"), a.get("sample_rate"),
                                  a.get("channels"))
    print("%-14s %8d B  %s/%s %dx%d %d fr  %s  %s" % (
        name, os.path.getsize(path), v.get("codec_name"), v.get("profile"),
        v.get("width") or 0, v.get("height") or 0, frames, sound,
        "OK" if not problems else "FAIL " + ", ".join(problems)))
    return not problems


def main(argv):
    if len(argv) != 2:
        sys.stderr.write("usage: %s OUTPUT_DIR\n" % argv[0])
        return 2
    out_dir = os.path.abspath(argv[1])
    if os.path.exists(out_dir):
        if not os.path.isdir(out_dir) or os.listdir(out_dir):
            sys.stderr.write("output must be a missing or empty folder: %s\n"
                             % out_dir)
            return 2
    else:
        os.makedirs(out_dir)
    ok = True
    for clip in CLIPS:
        make(out_dir, clip)
    for clip in CLIPS:
        ok = check(out_dir, clip) and ok
    print("%d clips, %s" % (len(CLIPS), "all OK" if ok else "FAILURES"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
