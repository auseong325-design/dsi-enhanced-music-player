"""Record the converter inputs and the notices for its pinned Windows dependencies.

Use --exe to compare FFmpeg with the frozen program and inspect the bundled
Tcl/Tk and defusedxml modules. No local paths are included in the output.
"""
import argparse
import hashlib
import importlib.metadata
from pathlib import Path
import subprocess
import sys

PACKAGES = ("pillow", "pillow_heif", "pypdfium2", "imageio-ffmpeg", "pyinstaller", "defusedxml")
INPUTS = ("prepare_media.py", "prepare_documents.py")

# Upstream texts kept beside this script. Paths are relative
# to the notices directory; versions must match the bundled components.
FFMPEG_TEXTS = ("ffmpeg-9.0.2/LICENSE.md", "ffmpeg-9.0.2/COPYING.GPLv3")
TCLTK_TEXTS = ("tcl-8.6.15/license.terms", "tk-8.6.15/license.terms")
ZLIB_TEXTS = ("zlib-1.3.1/LICENSE",)
PYTHON_RST = "python-3.12.10/license.rst"
PYTHON_RST_SECTION = "Licenses and Acknowledgements for Incorporated Software"


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def write_source_hashes(scripts, output):
    hashes = [sha256((scripts / name).read_bytes().replace(b"\r\n", b"\n")) + "  " + name
              for name in INPUTS]
    (output / "DSi-Media.exe.source").write_bytes(("\n".join(hashes) + "\n").encode("ascii"))


def read_text(path):
    return path.read_bytes().decode("utf8", errors="replace").replace("\r\n", "\n")


def banner(title):
    return "\n" + "=" * 72 + "\n" + title + "\n" + "=" * 72


def inspect_bundle(exe):
    """Return {'names': set, 'pyz': set, 'ffmpeg_sha256': str|None} from a PyInstaller onefile exe."""
    from PyInstaller.archive.readers import CArchiveReader, ZlibArchiveReader
    import tempfile

    archive = CArchiveReader(str(exe))
    names = set(archive.toc)
    pyz = set()
    for name in names:
        if name.endswith(".pyz"):
            with tempfile.TemporaryDirectory() as tmp:
                path = Path(tmp) / "a.pyz"
                path.write_bytes(archive.extract(name))
                pyz |= set(ZlibArchiveReader(str(path)).toc)
    ffmpeg = [n for n in names if n.replace("\\", "/").startswith("imageio_ffmpeg/binaries/ffmpeg")]
    return {"names": names, "pyz": pyz,
            "ffmpeg_name": Path(ffmpeg[0].replace("\\", "/")).name if ffmpeg else None,
            "ffmpeg_sha256": sha256(archive.extract(ffmpeg[0])) if ffmpeg else None}


def ffmpeg_section(bundle):
    import imageio_ffmpeg

    exe = Path(imageio_ffmpeg.get_ffmpeg_exe())
    digest = sha256(exe.read_bytes())
    if bundle and bundle["ffmpeg_sha256"] != digest:
        raise SystemExit("bundled FFmpeg differs from the local imageio-ffmpeg binary; rebuild first")

    def run(*args):
        out = subprocess.run([str(exe), "-hide_banner", *args], capture_output=True,
                             text=True, encoding="utf8", errors="replace", check=True)
        return out.stdout.replace("\r\n", "\n").strip()

    version = run("-version")
    first = version.splitlines()[0] if version else ""
    number = first.split()[2].split("-")[0] if first.startswith("ffmpeg version ") else "unknown"
    if number != '9.0.2':
        raise SystemExit(f'Update FFmpeg notices for {number} before packaging')
    return [banner("FFmpeg (bundled through imageio-ffmpeg)"),
            "Binary: " + exe.name,
            "SHA-256: " + digest,
            "",
            "This program runs an unmodified FFmpeg executable as a separate process.",
            "Its own build output follows verbatim (ffmpeg -version):",
            "",
            version,
            "",
            "License statement printed by this binary (ffmpeg -L):",
            "",
            run("-L"),
            "",
            "Upstream source and build references",
            f"  FFmpeg {number}: https://ffmpeg.org/releases/ffmpeg-{number}.tar.xz",
            f"  FFmpeg git tag:  https://git.ffmpeg.org/ffmpeg.git (tag n{number})",
            "  Windows build and its bundled libraries: https://www.gyan.dev/ffmpeg/builds/",
            "  Packaging: https://github.com/imageio/imageio-ffmpeg",
            "The configuration line above lists the external libraries linked into",
            "this build. Each remains under its own license."]


def write_notices(output, scripts, notices, exe=None):
    bundle = inspect_bundle(exe) if exe else None
    write_source_hashes(scripts, output)

    if sys.version.split()[0] != '3.12.10':
        raise SystemExit('Match the bundled CPython notices to the interpreter version')
    text = ["DSi Fliptune conversion engine", "Python " + sys.version.split()[0],
            "FFmpeg is supplied by imageio-ffmpeg. See the FFmpeg section below."]
    python_license = Path(sys.base_prefix) / "LICENSE.txt"
    if python_license.is_file():
        text.append(python_license.read_text("utf8", errors="replace"))
    for pkg in PACKAGES:
        dist = importlib.metadata.distribution(pkg)
        text.append(f"\n--- {pkg} {dist.version} ---")
        for item in sorted(dist.files or []):
            name = item.as_posix()
            if ".dist-info/licenses/" in name.lower() or ".dist-info/license" in name.lower():
                text.append(item.name)
                text.append(item.locate().read_text("utf8", errors="replace"))

    text += ffmpeg_section(bundle)
    for rel in FFMPEG_TEXTS:
        text += ["", f"--- FFmpeg {rel} ---", read_text(notices / rel)]

    include_tcltk = True
    if bundle:
        include_tcltk = any(n.lower().startswith(("_tkinter", "tcl86", "tk86")) for n in bundle["names"])
    if include_tcltk:
        import tkinter
        version = tkinter.Tcl().eval('info patchlevel')
        if version != '8.6.15':
            raise SystemExit('Match the Tcl/Tk notices to the packaged runtime')
        text.append(banner(f"Tcl/Tk {version} (bundled through tkinter)"))
        for rel in TCLTK_TEXTS:
            text += ["", f"--- {rel} ---", read_text(notices / rel)]

    text.append(banner("zlib (zlib1.dll from the Python Windows distribution)"))
    for rel in ZLIB_TEXTS:
        text.append(read_text(notices / rel))

    rst = read_text(notices / PYTHON_RST)
    start = rst.find(PYTHON_RST_SECTION)
    if start < 0:
        raise SystemExit(f"{PYTHON_RST}: section '{PYTHON_RST_SECTION}' not found")
    text.append(banner(f"Python {sys.version.split()[0]}: {PYTHON_RST_SECTION}"))
    text.append(rst[start:])

    if bundle:
        missing = [p for p in ("defusedxml",) if p not in bundle["pyz"]]
        if missing:
            raise SystemExit('Missing defusedxml in the built converter')
        text += ["", "Bundle check: FFmpeg " + ("matches" if bundle["ffmpeg_sha256"] else "not found")
                 + "; Tcl/Tk " + ("present" if include_tcltk else "absent")
                 + "; defusedxml " + ("absent" if missing else "present") + "."]

    body = "\n".join(text) + "\n"
    (output / "Media-NOTICES.txt").write_bytes(body.encode("utf8"))
    return body


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("output", type=Path)
    parser.add_argument("--scripts", type=Path, default=here,
                        help="directory holding prepare_media.py and prepare_documents.py")
    parser.add_argument("--notices", type=Path, default=here / "notices",
                        help="directory holding the upstream licence texts")
    parser.add_argument("--exe", type=Path, help="built DSi-Media.exe to cross-check")
    args = parser.parse_args()
    write_notices(args.output, args.scripts, args.notices, args.exe)


if __name__ == "__main__":
    main()
