"""Prepare read-only documents, photos, comics and DSi-sized AVI or MP4 files locally."""
import argparse
from contextlib import redirect_stdout
import json
from contextlib import ExitStack
import tarfile
import io
import os
import re
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from prepare_documents import FORMATS, convert_document, is_document

VIDEO = ("mp4 m4v mkv mov webm avi mpg mpeg m2v m2ts mts ts mxf flv wmv asf vob "
         "3gp 3g2 ogv ogg rm rmvb f4v dv divx xvid h264 264 avc h265 hevc av1 ivf y4m m1v gif apng dpg").split()
# Still pictures become zoomable DSPG pages. GIF and APNG stay movies (VIDEO).
PHOTO = ("jpg jpeg jpe jfif png webp avif tif tiff bmp dib tga icb vda vst pcx psd qoi "
         "ppm pgm pbm pnm pfm ico icns jp2 j2k j2c jpc jpf jpx dds xbm xpm sgi rgb rgba bw "
         "ras sun mpo heic heif hif").split()
COMIC = ["cbz", "zip", "cbt", "tar", "cbr", "rar", "cb7", "7z"]
PAGE_W, PAGE_H = 1024, 1536        # Largest 1x layer, same bounds as PDF pages.
MAX_PIXELS = 100_000_000           # Refuse decoding bigger pictures.
MAX_MEMBER = 256 << 20             # Largest CBZ image read into memory.
PRESETS = {"balanced": (256, 192, 15, 5), "light": (192, 144, 12, 6),
           "compact": (208, 156, 15, 6), "smooth": (192, 144, 24, 5), "detail": (256, 192, 18, 3),
           "pocket": (256, 192, 15, 5), "mp4": (224, 168, 15, 24)}


def ffmpeg_path():
    if getattr(sys, "frozen", False):
        folder = Path(sys._MEIPASS) / "imageio_ffmpeg" / "binaries"
        return str(next(folder.glob("ffmpeg-*.exe")))
    if exe := shutil.which("ffmpeg"):
        return exe
    import imageio_ffmpeg
    return imageio_ffmpeg.get_ffmpeg_exe()


def write_page(f, pic):
    """Write three independent layers. A viewport never needs more than six tiles."""
    from PIL import Image
    layers = []
    for scale in (4, 2, 1):
        w, h = pic.width // scale, pic.height // scale
        level = pic if scale == 1 else pic.resize((w, h), Image.Resampling.LANCZOS)
        tiles = [(x, y) for y in range(0, h, 192) for x in range(0, w, 256)]
        table = f.tell()
        f.write(bytes(8 * len(tiles)))
        chunks = []
        for x, y in tiles:
            offset = f.tell()
            tile = level.crop((x, y, min(w, x+256), min(h, y+192)))
            tile.save(f, "JPEG", quality=91, subsampling=2, progressive=False)
            size = f.tell() - offset
            if f.tell() > 0x7fff_ffff or not 0 < size <= 256 * 1024:
                raise ValueError("Page file too large. Split this PDF first.")
            chunks.append((offset, size))
        end = f.tell()
        f.seek(table)
        for chunk in chunks:
            f.write(struct.pack("<II", *chunk))
        f.seek(end)
        layers.append((table, w, h))
    return layers


def finish_pages(f, entries):
    end = f.tell()
    f.seek(0)
    f.write(struct.pack("<4sIII", b"DSPG", 2, len(entries)//3, end))
    for entry in entries:
        f.write(struct.pack("<IHH", *entry))


def pad_page(pic):
    from PIL import Image
    canvas = Image.new("RGB", ((pic.width+3)//4*4, (pic.height+3)//4*4), "white")
    canvas.paste(pic)
    return canvas


def write_dspg(dest, count, pages, label):
    """Write `count` pictures (each within 1024x1536) as one DSPG v2 file."""
    if not 1 <= count <= 65535:
        raise ValueError("Page count is outside 1..65535")
    with dest.open("xb") as f:
        f.write(bytes(16 + count * 24))
        entries = []
        for index, pic in enumerate(pages):
            if index >= count or not (1 <= pic.width <= PAGE_W and 1 <= pic.height <= PAGE_H):
                raise ValueError("Unexpected page size or count")
            entries.extend(write_page(f, pad_page(pic)))
            if index == 0 or (index+1) % 10 == 0 or index+1 == count:
                print(f"  {label:<4} {index+1} / {count}", flush=True)
        if len(entries) != 3 * count:
            raise ValueError("Missing pages")
        finish_pages(f, entries)


def pdf_pages(src, dest):
    import pypdfium2 as pdfium

    with pdfium.PdfDocument(src) as doc:
        count = len(doc)
        if not 1 <= count <= 65535:
            raise ValueError("PDF page count is outside 1..65535")

        def render():
            for index in range(count):
                page = doc[index]
                try:
                    w, h = page.get_size()
                    if not (0 < w < 1e7 and 0 < h < 1e7):
                        raise ValueError("Invalid PDF page dimensions")
                    # Keep a single full-colour page in memory. Nominal 1x is
                    # full width and the ARM9 also decodes at 2x and 4x.
                    bitmap = page.render(scale=min(PAGE_W/w, PAGE_H/h), rev_byteorder=True)
                    try:
                        pic = bitmap.to_pil().convert("RGB")
                    finally:
                        bitmap.close()
                finally:
                    page.close()
                if not (1 <= pic.width <= PAGE_W+1 and 1 <= pic.height <= PAGE_H+1):
                    raise ValueError("Unexpected rendered page size")
                yield pic.crop((0, 0, min(pic.width, PAGE_W), min(pic.height, PAGE_H)))

        write_dspg(dest, count, render(), "PDF")


# EXIF orientation 2..8 as PIL transposes, applied after shrinking.
ORIENT = {2: "FLIP_LEFT_RIGHT", 3: "ROTATE_180", 4: "FLIP_TOP_BOTTOM", 5: "TRANSPOSE",
          6: "ROTATE_270", 7: "TRANSVERSE", 8: "ROTATE_90"}


def fit_photo(im):
    """Return one RGB page within 1024x1536: aspect kept, EXIF upright, alpha on white."""
    from PIL import Image, ImageCms
    try:
        turn = ORIENT.get(int(im.getexif().get(0x0112, 1)))
    except Exception:
        turn = None
    w, h = im.size
    if not 0 < w * h <= MAX_PIXELS:
        raise ValueError(f"Picture is {w}x{h}; limit is {MAX_PIXELS:,} pixels")
    sw, sh = (h, w) if turn in ("TRANSPOSE", "ROTATE_270", "TRANSVERSE", "ROTATE_90") else (w, h)
    scale = min(PAGE_W / sw, PAGE_H / sh)
    size = (max(1, min(PAGE_W, round(sw * scale))), max(1, min(PAGE_H, round(sh * scale))))
    raw = size if (sw, sh) == (w, h) else size[::-1]
    if scale < 1:
        try:   # JPEG and MPO decode straight at 1/2..1/8 size.
            im.draft(None, raw)
        except Exception:
            pass
    im.load()
    icc = im.info.get("icc_profile")
    mode = im.mode
    if mode in ("I", "F") or mode.startswith("I;16"):
        # 16-bit and integer greys keep their range; float greys are 0..1.
        im = im.convert("F") if mode == "F" else im.convert("I")
        hi = 1.0 if mode == "F" else im.getextrema()[1]
        im = im.point(lambda v: v * (255 / 65535 if hi > 255 else 255 if mode == "F" else 1)).convert("L")
        icc = None
    elif mode == "P" and "transparency" in im.info or mode in ("PA", "LA", "La", "RGBa"):
        im = im.convert("RGBA")
    elif mode not in ("RGB", "RGBA", "L", "CMYK"):
        im = im.convert("RGB")
    alpha = im.mode == "RGBA"
    if icc and im.mode in ("RGB", "RGBA", "CMYK", "L"):
        try:   # Wide-gamut and CMYK pictures look right only after conversion.
            im = ImageCms.profileToProfile(im, io.BytesIO(icc), ImageCms.createProfile("sRGB"),
                                           outputMode="RGBA" if alpha else "RGB")
        except Exception:
            pass
    im = im.convert("RGBA" if alpha else "RGB")
    if raw != im.size:
        if raw[0] < im.width:
            im = im.resize(raw, Image.Resampling.LANCZOS, reducing_gap=3.0)
        else:
            # Whole-pixel enlargement keeps small art crisp; finish smoothly.
            k = min(raw[0] // im.width, raw[1] // im.height)
            if k >= 2:
                im = im.resize((im.width * k, im.height * k), Image.Resampling.NEAREST)
            if im.size != raw:
                im = im.resize(raw, Image.Resampling.LANCZOS)
    if turn:
        im = im.transpose(getattr(Image.Transpose, turn))
    if alpha:
        page = Image.new("RGB", im.size, "white")
        page.paste(im, mask=im.getchannel("A"))
        im = page
    return im


HEIF = ("heic", "heif", "hif")


def heif_picture(src):
    """Open HEIC/HEIF with pillow-heif (libheif): grid tiles joined, irot/imir
    applied with EXIF orientation reset to 1, ICC kept. None if unavailable."""
    try:
        from pillow_heif.as_plugin import HeifImageFile
    except ImportError:
        return None
    try:
        im = HeifImageFile(src if hasattr(src, "read") else str(src))
    except Exception:
        return None
    w, h = im.size
    if not 0 < w * h <= MAX_PIXELS:
        im.close()
        raise ValueError(f"Picture is {w}x{h}; limit is {MAX_PIXELS:,} pixels")
    try:
        im.load()
    except Exception:
        im.close()
        return None
    return im


def ffmpeg_still(src, work):
    """Decode a HEIC/HEIF/AVIF still with the local FFmpeg; None if it cannot.
    Tiled (phone) HEIC loses its ICC profile here, so pillow-heif comes first."""
    out = work / "still.png"
    try:
        exe = ffmpeg_path()
    except Exception:
        return None
    shrink = ["-vf", f"scale='min(iw,{PAGE_W*2})':'min(ih,{PAGE_H*2})'"
              ":force_original_aspect_ratio=decrease:flags=lanczos"]
    # Phone HEIC is a grid of tiles that FFmpeg joins in its own filter graph,
    # which refuses -vf; such pictures are shrunk later by Pillow instead.
    for scale in (shrink, []):
        try:
            subprocess.run([exe, "-nostdin", "-hide_banner", "-v", "error",
                            "-protocol_whitelist", "file", "-i", str(Path(src).resolve()),
                            "-frames:v", "1", *scale,
                            "-update", "1", "-c:v", "png", "-pix_fmt", "rgba", "-y", out.name],
                           check=True, cwd=work, timeout=600, capture_output=True)
        except Exception:
            continue
        if out.is_file() and out.stat().st_size:
            return out
    return None


def photo_pages(src, dest, work):
    from PIL import Image
    ext = src.suffix.lower()[1:]
    im = heif_picture(src) if ext in HEIF else None
    try:
        im = im if im is not None else Image.open(src)
    except Image.DecompressionBombError as err:
        raise ValueError(f"Picture too large: {err}") from None
    except Exception:
        still = ffmpeg_still(src, work) if ext in (*HEIF, "avif") else None
        if not still:
            if ext in HEIF:
                raise ValueError("HEIC/HEIF 미지원: 이 PC의 pillow-heif와 FFmpeg가 이 사진을 디코딩하지 못합니다. "
                                 "JPEG나 PNG로 내보낸 뒤 다시 변환하세요.") from None
            raise ValueError("Pillow cannot open this picture.") from None
        im = Image.open(still)
    with im:
        # Multi-page TIFF and MPO become several pages. ICO, ICNS and PSD
        # keep their largest or merged picture; animations keep frame one.
        count = getattr(im, "n_frames", 1) if im.format in ("TIFF", "MPO") else 1

        def frames():
            for index in range(count):
                if count > 1:
                    im.seek(index)
                yield fit_photo(im)

        write_dspg(dest, count, frames(), "IMG")


def natural(name):
    return [int(part) if part.isdigit() else part.casefold() for part in re.split(r"(\d+)", name)]


def comic_stream(src, work, resources):
    """Spool a solid archive once to a single private file. Never extract a path."""
    if src.suffix.lower() in (".cbt", ".tar"):
        return resources.enter_context(src.open("rb"))
    tar = (Path(os.environ["SystemRoot"]) / "System32" / "tar.exe"
           if os.name == "nt" else shutil.which("bsdtar"))
    if not tar or not Path(tar).is_file():
        raise ValueError("RAR and 7z comics require bsdtar. Windows includes tar.exe.")
    data = resources.enter_context(tempfile.TemporaryFile(dir=work))
    # @archive reads entries from the source archive, preserving their names
    # solely for sorting. Discard partial output if the reader reports an error.
    with subprocess.Popen([str(tar), "-cf", "-", "--format=pax", "@" + str(src.resolve())],
                          stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, cwd=work) as proc:
        try:
            while block := proc.stdout.read(1 << 20):
                if data.tell() + len(block) > 0x7fff_ffff:
                    raise ValueError("Unpacked comic exceeds 2 GiB.")
                data.write(block)
            if proc.wait() != 0:
                raise ValueError("Unsupported, encrypted or damaged RAR/7z comic.")
        finally:
            if proc.poll() is None:
                proc.kill()
    data.seek(0)
    return data


def comic_pages(src, dest):
    """Sort by path and read one picture at a time. No entry is extracted."""
    from PIL import Image
    with ExitStack() as resources:
        if src.suffix.lower() in (".cbz", ".zip"):
            archive = resources.enter_context(zipfile.ZipFile(src))
            entries = ((i.filename, i.file_size, i) for i in archive.infolist() if not i.is_dir())
            reader = archive.open
        else:
            data = comic_stream(src, dest.parent, resources)
            archive = resources.enter_context(tarfile.open(fileobj=data, mode="r:"))
            entries = ((i.name, i.size, i) for i in archive if i.isfile())
            reader = archive.extractfile
        pictures = []
        for index, (name, size, entry) in enumerate(entries):
            if index >= 65535:
                raise ValueError("Too many files in comic.")
            name = name.replace("\\", "/")
            while name.startswith("./"):
                name = name[2:]
            ext = name.rsplit(".", 1)[-1].lower()
            if (ext not in (*PHOTO, "gif", "apng") or name.startswith("/") or ":" in name
                    or any(p.startswith(".") or p == "__MACOSX" for p in name.split("/"))):
                continue
            if not 0 < size <= MAX_MEMBER or getattr(entry, "flag_bits", 0) & 1:
                raise ValueError(f"Invalid or encrypted comic page: {name}")
            pictures.append((name, size, entry, ext))
        pictures.sort(key=lambda i: natural(i[0]))
        if not pictures:
            raise ValueError("No supported pictures in this comic.")

        def pages():
            for name, size, entry, ext in pictures:
                with reader(entry) as member:
                    image = member.read(size+1)
                if len(image) != size:
                    raise ValueError(f"Incomplete comic page: {name}")
                try:
                    im = heif_picture(io.BytesIO(image)) if ext in HEIF else None
                    with (im if im is not None else Image.open(io.BytesIO(image))) as im:
                        page = fit_photo(im)
                except ValueError:
                    raise
                except Exception:
                    raise ValueError(f"Cannot decode comic page: {name}") from None
                del image
                yield page

        write_dspg(dest, len(pictures), pages(), "BOOK")


def video_input(src, work):
    local = ["-protocol_whitelist", "file,pipe"]
    if src.suffix.lower() != ".dpg":
        return [*local, "-i", str(src.resolve()), "-map", "0:V:0", "-map", "0:a:0?"]
    # MoonShell 0..4 store separate elementary streams and their byte ranges.
    # https://dpg4x.sourceforge.net/dpg.html
    with src.open("rb") as stream:
        header = stream.read(36)
        if len(header) != 36 or header[:3] != b"DPG" or header[3] not in b"01234":
            raise ValueError("Unknown DPG header.")
        _, rate, hz, kind, ao, an, vo, vn = struct.unpack_from("<8I", header, 4)
        if rate <= 60:
            rate *= 256
        length = src.stat().st_size
        if (not 256 <= rate <= 60*256 or not vn or vo < 36 or vo+vn > length or
                (an and (ao < 36 or ao+an > length or max(ao,vo) < min(ao+an,vo+vn)))):
            raise ValueError("Invalid DPG size or frame rate.")

        def extract(name, pos, size):
            stream.seek(pos)
            with (work / name).open("xb") as out:
                while size:
                    chunk = stream.read(min(size, 1 << 20))
                    if not chunk:
                        raise ValueError("Incomplete DPG stream.")
                    out.write(chunk)
                    size -= len(chunk)

        extract("picture.m1v", vo, vn)
        args = [*local, "-f", "mpegvideo", "-r", f"{rate}/256", "-i", "picture.m1v"]
        if not an:
            return [*args, "-map", "0:v:0"]
        extract("sound.bin", ao, an)
        codec = "ogg" if kind == 3 else "gsm" if kind == 1 and hz == 8000 else "mp3"
        return [*args, *local, "-f", codec, "-i", "sound.bin", "-map", "0:v:0", "-map", "1:a:0"]


def copy_video(src, work, segment):
    """Keep each compressed picture. Replace only the first audio track with AAC-LC."""
    base = [ffmpeg_path(), "-nostdin", "-hide_banner", "-protocol_whitelist", "file,pipe",
            "-i", str(src.resolve()), "-map", "0:V:0", "-c:v", "copy"]
    # Use the bundled binary, without a separate ffprobe installation. Read the
    # mapped OUTPUT stream, not a cover, subtitle, filename or other input track.
    probe = subprocess.run([*base, "-frames:v", "1", "-f", "framehash", "-"],
                           cwd=work, capture_output=True, check=True)
    info = probe.stderr.decode("utf-8", errors="replace").rsplit("Output #0,", 1)[-1]
    profile = re.search(r"(?m)^\s*Stream #0:0[^\n]*?: Video: ([^\r\n]+)", info)
    size = re.search(rb"(?m)^#dimensions 0:\s*(\d+)x(\d+)", probe.stdout)
    codec = re.search(rb"(?m)^#codec_id 0:\s*(\w+)", probe.stdout)
    description = profile[1] if profile else ""
    allowed = {b"h264": ("h264 (Baseline)", "h264 (Constrained Baseline)"),
               b"mpeg4": ("mpeg4 (Simple Profile)",), b"vp8": ("vp8,",),
               b"mjpeg": ("mjpeg (Baseline)",)}
    if (not size or not codec or not description.startswith(allowed.get(codec[1], ())) or
            not re.search(r"\byuvj?420p\b", description) or
            re.search(r"(?i)interlaced|(?:top|bottom) first", description) or
            "rotation of" in info):
        raise ValueError("원본 영상 유지가 어려운 형식입니다. 기본 설정으로 변환하세요.")
    w, h = map(int, size.groups())
    rate = re.search(r"(\d+(?:\.\d+)?) (?:fps|tbr)\b", description)
    if (min(w, h) < 2 or max(w, h) > 352 or min(w, h) > 288 or (w | h) % 2
            or not rate or not 1 <= float(rate[1]) <= 60):
        raise ValueError("크기나 재생 속도가 직접 재생 범위를 넘습니다. 기본 설정으로 변환하세요.")
    print(f"  {codec[1].decode()} {w}×{h} 그대로 복사, 소리가 있으면 AAC로 변환", flush=True)
    subprocess.run([*base, "-loglevel", "error", "-map", "0:a:0?", "-map_metadata", "-1",
                    "-map_chapters", "-1", "-af", "aresample=async=1:first_pts=0", "-ac", "2",
                    "-ar", "44100", "-c:a", "aac", "-profile:a", "aac_low", "-b:a", "160k",
                    "-f", "segment", "-segment_time", str(segment), "-reset_timestamps", "1",
                    "-segment_format", "matroska", "part-%05d.mkv"], cwd=work, check=True)
    parts = sorted(work.glob("part-*.mkv"))
    if not parts:
        raise ValueError("No video frames")
    for part in parts:
        with part.open("rb") as f:
            if f.read(4) != b"\x1a\x45\xdf\xa3" or part.stat().st_size > 0x7fff_ffff:
                raise ValueError("Invalid or oversized Matroska segment.")
    return parts


def encode_video(src, work, preset, segment=1200):
    if preset == "keep":
        return copy_video(src, work, segment)
    w, h, fps, q = PRESETS[preset]
    # Respect display aspect ratio, including anamorphic material and rotation.
    scale = (f"scale='if(gt(dar,4/3),{w},max(2,trunc({h}*dar/2)*2))':"
             f"'if(gt(dar,4/3),max(2,trunc({w}/dar/2)*2),{h})':flags=lanczos")
    audio = (["-c:a", "libmp3lame", "-b:a", "192k", "-ar", "44100"] if preset in ("compact", "pocket")
             else ["-c:a", "pcm_s16le", "-ar", "47605"])
    # One packet per progressive I/P picture and an I picture every second
    # keep decoding and seeking on ARM9 independent of the original codec.
    pocket = preset == "pocket"
    container = "mp4" if preset == "mp4" else "avi"
    if preset == "mp4":
        audio = ["-c:a", "aac", "-profile:a", "aac_low", "-b:a", "160k", "-ar", "44100"]
        video = ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-profile:v", "baseline",
                 "-crf", str(q), "-refs", "2", "-threads:v", "1"]
    elif pocket:
        video = ["-pix_fmt", "yuv420p", "-c:v", "mpeg4", "-vtag", "XVID",
                 "-q:v", str(q), "-threads:v", "1"]
    else:
        video = ["-pix_fmt", "yuvj420p", "-c:v", "mjpeg", "-huffman", "default",
                 "-q:v", str(q), "-threads:v", "2"]
    if pocket or preset == "mp4":
        video += ["-g", str(fps), "-bf", "0", "-force_key_frames", f"expr:gte(t,n_forced*{segment})"]
    args = [ffmpeg_path(), "-nostdin", "-hide_banner", "-loglevel", "error", "-stats",
            *video_input(src, work), "-map_metadata", "-1", "-map_chapters", "-1", "-sn", "-dn",
            "-vf", f"fps={fps},{scale},setsar=1", *video, "-af", "aresample=async=1:first_pts=0",
            *audio, "-ac", "2", "-f", "segment",
            "-segment_time", str(segment), "-reset_timestamps", "1", "-segment_format", container,
            f"part-%05d.{container}"]
    subprocess.run(args, check=True, cwd=work)
    parts = sorted(work.glob("part-*."+container))
    if not parts:
        raise ValueError("No video frames")
    for part in parts:
        with part.open("rb") as f:
            head = f.read(65536)
        if preset == "mp4":
            if head[4:8] != b"ftyp" or part.stat().st_size > 0x7fff_ffff:
                raise ValueError("Invalid or oversized MP4 segment.")
            continue
        if (head[:4] != b"RIFF" or head[8:12] != b"AVI "
                or (b"XVID" if pocket else b"MJPG") not in head
                or (not pocket and b"\xff\xd8" not in head) or struct.unpack_from("<I", head, 4)[0]+8 != part.stat().st_size):
            raise ValueError("Incomplete or extended AVI. Use a shorter segment.")
    return parts


def prepare(src, out=None, preset="balanced", segment=1200, *, scratch=None):
    src = Path(src).resolve(strict=True)
    folder = Path(out).resolve() if out else src.parent / "DSi Media"
    if not src.is_file() or src.suffix.lower()[1:] not in ["pdf", *FORMATS, *PHOTO, *COMIC, *VIDEO]:
        raise ValueError("Choose a video, picture, comic ZIP, PDF, EPUB, FB2, FBZ, TCR, HTML, DOCX, ODT or RTF file.")
    folder.mkdir(parents=True, exist_ok=True)
    ext = src.suffix.lower()[1:]
    stem = src.name[:-8] if src.name.lower().endswith(".fb2.zip") else src.stem
    suffix = (".md" if is_document(src) else ".dspg" if ext in ("pdf", *PHOTO, *COMIC)
              else {"mp4": ".mp4", "keep": ".mkv"}.get(preset, ".avi"))
    if (folder / (stem + suffix)).exists():
        raise FileExistsError(folder / (stem + suffix))
    with tempfile.TemporaryDirectory(prefix=".prepare-", dir=scratch or folder) as temp:
        work = Path(temp)
        if suffix == ".dspg":
            parts = [work / "document.dspg"]
            if ext == "pdf":
                pdf_pages(src, parts[0])
            elif ext in COMIC:
                comic_pages(src, parts[0])
            else:
                photo_pages(src, parts[0], work)
        elif suffix == ".md":
            parts = convert_document(src, work)
        else:
            parts = encode_video(src, work, preset, segment)
        targets = [folder / (stem + (f" - {i+1:03d}" if len(parts) > 1 else "") + suffix)
                   for i in range(len(parts))]
        if any(t.exists() for t in targets):
            raise FileExistsError("An output with that name already exists.")
        for part, target in zip(parts, targets):
            # Never replace originals, even when another process races us.
            if os.name == "nt":
                part.rename(target)
            else:
                try:
                    os.link(part, target)
                except FileExistsError:
                    raise
                except OSError:
                    with part.open("rb") as reader, target.open("xb") as writer:
                        shutil.copyfileobj(reader, writer)
            print(f"  OK   {target}  ({target.stat().st_size:,} B)", flush=True)
        return targets


def desktop_batch(args):
    """One engine per batch. Send filenames on stdin so Windows' argv limit never splits a list."""
    if args.out is None or args.files:
        raise ValueError("Specify the output directory and pass the list on stdin.")
    folder, scratch = args.out.resolve(strict=True), args.desktop_batch.resolve(strict=True)
    if scratch.parent != folder or not scratch.name.startswith(".dsimusic-") or not scratch.is_dir():
        raise ValueError("Invalid working directory.")
    inputs = json.load(sys.stdin.buffer)
    if not isinstance(inputs, list) or not 1 <= len(inputs) <= 512 or not all(isinstance(s, str) for s in inputs):
        raise ValueError("Invalid batch size or file list.")
    for i, src in enumerate(inputs):
        print(json.dumps({"start": i}), flush=True)
        try:
            with redirect_stdout(sys.stderr):
                targets = prepare(src, folder, args.preset, args.minutes * 60, scratch=scratch)
            result = {"files": [p.name for p in targets]}
        except FileExistsError as error:
            result = {"exists": str(error)}
        except Exception as error:
            result = {"error": str(error)[:500]}
        print(json.dumps(result), flush=True)
    return 0


def main():
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="*")
    parser.add_argument("-o", "--out", type=Path, help="Default: DSi Media beside the source")
    parser.add_argument("--preset", choices=[*PRESETS, "keep"], default="balanced",
                        help="balanced 256/15 PCM, light 192/12 PCM, compact 208/15 MP3, smooth 192/24 PCM, detail 256/18 PCM, pocket MPEG-4 256/15 MP3, mp4 H.264 224/15 AAC, keep original compatible video + AAC in MKV")
    parser.add_argument("--minutes", type=int, choices=range(1, 21), default=20, metavar="1..20")
    parser.add_argument("--no-pause", action="store_true")
    parser.add_argument("--desktop-batch", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.desktop_batch:
        return desktop_batch(args)
    if not args.files:
        import tkinter as tk
        from tkinter.filedialog import askopenfilenames
        win = tk.Tk()
        win.withdraw()
        names = askopenfilenames(title="DSi Music · 동영상, 사진 또는 문서 선택", filetypes=[
            ("동영상 · 사진 · 문서", " ".join("*."+ext for ext in ["pdf", *FORMATS, *PHOTO, *COMIC, *VIDEO])),
            ("All", "*")])
        win.destroy()
        args.files = [Path(name) for name in names]
    if not args.files:
        return 0
    if (getattr(sys, "frozen", False) and not args.no_pause and sys.stdin.isatty()
            and "--preset" not in sys.argv and any(f.suffix.lower()[1:] in VIDEO for f in args.files)):
        print("영상 변환 설정   |   Enter 키로 기본값 선택")
        print("1 기본 256px 15fps PCM    2 용량 절약 208px 15fps MP3    3 저부하 192px 12fps PCM")
        print("4 부드럽게 192px 24fps PCM    5 고화질 256px 18fps PCM    6 장편 MPEG-4 256px 15fps MP3")
        print("7 소형 MP4 224px 15fps H.264 + AAC    8 원본 영상 유지, 소리만 AAC로 (MKV)")
        args.preset = {"2": "compact", "3": "light", "4": "smooth", "5": "detail",
                       "6": "pocket", "7": "mp4", "8": "keep"}.get(input("1 ~ 8   ").strip(), "balanced")
    print("DSi Music   |   PC 미디어 변환   |   " + args.preset, flush=True)
    errors = 0
    for src in args.files:
        print(f"\n{src}", flush=True)
        try:
            prepare(src, args.out, args.preset, args.minutes * 60)
        except FileExistsError as err:
            errors += 1
            print(f"  같은 이름이 있어 건너뜁니다. 다른 출력 폴더나 파일명을 선택하세요.  {err}",
                  file=sys.stderr, flush=True)
        except Exception as err:
            errors += 1
            print(f"  변환 실패  {err}", file=sys.stderr, flush=True)
    print(f"\n완료 {len(args.files)-errors}개   실패 {errors}개")
    if len(args.files) > errors:
        print("생성된 AVI, MP4, MKV, DSPG, MD 파일을 SD 카드에 복사하세요.")
    if getattr(sys, "frozen", False) and not args.no_pause and sys.stdin.isatty():
        input("Enter 키를 누르면 닫습니다.")
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
