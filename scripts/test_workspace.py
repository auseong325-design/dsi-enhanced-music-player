"""Check local staging and offline gallery boundaries with disposable files."""
import base64
from contextlib import redirect_stdout
import hashlib
from io import StringIO
import json
import os
from pathlib import Path
import re
import shutil
import struct
import tempfile
import unittest
from unittest import mock
import zipfile

import check_ds
import gallery
import workspace as ws


class LocalArtifacts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = ws.ROOT / "artifacts/music"
        cls.version, cls.digests = ws.check_standard(cls.build)
        cls.name = f"DSi-Music-{cls.version}-SD.zip"

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.archive = self.root / self.name
        for item in ("player-files.sha256", "dsi_music.sha256", *self.digests, *ws.LINK_NOTICES):
            dest = self.root / item
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(self.build / item, dest)

    def test_sd_layout(self):
        (self.root / "_dsimusic.cfg").write_bytes(b"personal data")
        (self.root / "themes" / "user.txt").write_bytes(b"personal data")
        ws.stage_sd(self.root)
        known = self.archive.read_bytes()
        ws.stage_sd(self.root)
        self.assertEqual(self.archive.read_bytes(), known)
        with zipfile.ZipFile(self.archive) as z:
            expect = {"roms/dsi_music.nds": "dsi_music.nds"}
            for key in (ws.ROOT / "player/tools/themes.txt").read_text("ascii").splitlines():
                for file in ("theme.ini", "theme.pak"):
                    expect[f"_dsimusic/themes/{key}/{file}"] = f"themes/{key}/{file}"
            self.assertCountEqual([file for file in z.namelist() if file.startswith(("roms/", "_dsimusic/"))], expect)
            self.assertTrue({"START.txt", "QuickStart.ko.md", "QuickStart.en.md", "CREDITS.md",
                             "licenses/fonts/Galmuri-OFL.txt", "licenses/fonts/Noto-OFL.txt",
                             "licenses/codecs/helix/RPSL.txt", "NOTICE.txt", "LICENSE.txt",
                             "licenses/toolchain/blocksds-libnds-LICENSE.txt"} <= set(z.namelist()))
            self.assertFalse(any(n.startswith("PC/") or n.endswith(".exe") for n in z.namelist()))
            for dest, source in expect.items():
                self.assertEqual(z.read(dest), (self.build / source).read_bytes())
        ws.check_artifacts(self.root)
        with zipfile.ZipFile(self.archive, "a") as z:
            z.writestr("_dsimusic.cfg", b"extra")
        with self.assertRaises(SystemExit):
            ws.check_artifacts(self.root)
        # Even an internally consistent checksum must not allow extra files.
        digest = hashlib.sha256(self.archive.read_bytes()).hexdigest()
        (self.root / (self.name + ".sha256")).write_bytes(f"{digest}  {self.name}\n".encode())
        with self.assertRaisesRegex(SystemExit, "inventory"):
            ws.check_artifacts(self.root)

    def test_desktop_layout(self):
        app = Path("PC") / ws.PC_NAME
        for item in (app, app.with_suffix(".exe.sha256"), app.with_suffix(".exe.inputs"),
                     *ws.LINK_NOTICES, *(Path("PC") / n for n in ws.PC_NOTICES)):
            dest = self.root / item
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(self.build / item, dest)
        for private in ("PC/identity.bin", "_dsimusic/wifi/pairing.dat", "PC/DSi-WiFi.exe", "PC/DSi-Media.exe",
                        "PC/DSi-USB-Audio.exe", "experiments/wifi/random.dat", "PC/Integration.dll", "PC/settings.json"):
            path = self.root / private
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"test-only sentinel")
        ws.stage_desktop(self.root)
        archive = self.root / f"DSi-Music-{self.version}.zip"
        known = ws.digest_file(archive)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual([n for n in z.namelist() if n.startswith("PC/") and n.endswith(".exe")], [app.as_posix()])
            self.assertTrue(set(ws.player_documents(self.root)) <= set(z.namelist()))
            self.assertIn("PC/Install-Converter.cmd", z.namelist())
            self.assertIn("PC/Converter/prepare_media.py", z.namelist())
            self.assertIn("PC/Converter/to_dpg.py", z.namelist())
            self.assertFalse(any("xvid/" in n or "ffmpeg" in n.lower() or ".venv" in n for n in z.namelist()))
            self.assertEqual([n for n in z.namelist() if n.endswith(".nds")], ["SD/roms/dsi_music.nds"])
            self.assertCountEqual([n for n in z.namelist() if n.startswith("SD/")],
                                  ["SD/" + name for name in ws.sd_entries(self.digests)])
            self.assertFalse(any(n.endswith((".bin", ".dat", ".log", ".dll", ".json", ".pfx")) for n in z.namelist()))
            self.assertFalse(any(z.getinfo(n).file_size < 100 and b"test-only sentinel" in z.read(n)
                                 for n in z.namelist()))
        ws.stage_desktop(self.root)
        self.assertEqual(ws.digest_file(archive), known)
        # An incomplete lab build stays outside the package and is still flagged by the workspace check.
        with self.assertRaisesRegex(SystemExit, "Missing build manifest"):
            ws.check_artifacts(self.root)
        (self.root / "experiments/wifi").rename(self.root / "unrelated")
        ws.check_artifacts(self.root)
        stamp = self.root / app.with_suffix(".exe.inputs")
        original = stamp.read_bytes()
        stamp.write_bytes(b"stale")
        with self.assertRaisesRegex(SystemExit, "current player"):
            ws.stage_desktop(self.root)
        stamp.write_bytes(original)
        (self.root / app).write_bytes(b"MZ DSi-WiFi.dll")
        (self.root / app.with_suffix(".exe.sha256")).write_bytes(
            f"{ws.digest_file(self.root / app)}  {app.name}\n".encode())
        with self.assertRaisesRegex(SystemExit, "integrated desktop"):
            ws.stage_desktop(self.root)
        self.assertEqual(ws.digest_file(archive), known)

    def test_pc_shots(self):
        folder = self.root / "desktop-captures"
        installed = [src.split("/")[1] for src in self.digests if src.endswith("/theme.ini")]
        self.assertFalse(gallery.desktop_views(self.root, installed))
        shutil.copytree(self.build / "desktop-captures", folder)
        shots = gallery.desktop_views(self.root, installed)
        # Korean and English for every installed theme (tools/themes.txt).
        self.assertEqual(len(shots), 2 * len(installed))
        for name, encoded in shots.items():
            stem = {"ipod":"ipod-songs", "classicamp":"classicamp-player", "diner":"diner-player",
                    "luna":"luna-player"}.get(name, name.replace("itunes", "itunes-flow"))
            self.assertEqual(base64.b64decode(encoded.split(",")[1]), (folder / (stem + ".png")).read_bytes())
        (folder / "prism-en.png").write_bytes(b"broken")
        with self.assertRaisesRegex(SystemExit, "Windows capture"):
            gallery.desktop_views(self.root, installed)

    def test_refuse_changed_sources(self):
        target = self.root / "player-files.sha256"
        self.archive.write_bytes(b"last good package")
        original = target.read_bytes()
        for invalid in (original * 2, original.split(b"\n", 1)[1], original.replace(b"dsi_music.nds", b"../x")):
            target.write_bytes(invalid)
            with self.assertRaises(SystemExit):
                ws.stage_sd(self.root)
        target.write_bytes(original)
        (self.root / "themes/lagoon/theme.pak").write_bytes(b"short")
        with self.assertRaises(SystemExit):
            ws.stage_sd(self.root)
        self.assertEqual(self.archive.read_bytes(), b"last good package")

    def test_gallery(self):
        emu = self.root / "emulator"
        for dev in ("sd", "slot"):
            for scenario in ("stress", "display"):
                target = emu / f"{scenario}-{dev}"
                target.mkdir(parents=True)
                shutil.copyfile(self.build / "emulator" / target.name / "Play-0001.csv", target / "Play-0001.csv")
        frames = emu / "themes-sd"
        shutil.copytree(self.build / "emulator/themes-sd", frames, ignore=shutil.ignore_patterns("*.log"))
        for name in ("chimes-sd", "preferences-sd", "preferences-ko-sd", "english-sd"):
            shutil.copytree(self.build / "emulator" / name, emu / name, ignore=shutil.ignore_patterns("*.log"))
        for name in ("summary.txt", "player-files.sha256"):
            shutil.copyfile(self.build / "emulator" / name, emu / name)
        gallery.render_gallery(self.root, self.version, self.digests)
        output = self.root / "Theme-Gallery.html"
        body = output.read_text(encoding="utf8")
        data = json.loads(re.search(r'id="captures">(.+?)</script>', body)[1])
        self.assertEqual(len(data["themes"]), (len(self.digests)-1)//2)
        for key in ("grids", "englishGrid"):
            self.assertEqual(len(data[key]), (len(data["themes"])+8)//9)
        self.assertEqual(len(data["guide"]), len(gallery.GUIDE))
        self.assertEqual(data["views"], [label for _, label in gallery.VIEWS])
        self.assertIn("X 메뉴", data["views"])
        self.assertIn("View cycle", [item["en"]["label"] for item in data["guide"]])
        self.assertEqual(len(data["series"]), 2)
        for row in data["series"]:
            self.assertGreaterEqual(row["samples"], 60)
            self.assertEqual(len(row["counts"]), 4)
            active, eco, saver, off = row["display"]
            self.assertTrue(active > eco > saver >= off == 0)
        for shot, (name, _, _) in zip(data["guide"], gallery.GUIDE, strict=True):
            self.assertNotEqual(shot["shot"], shot["en"]["shot"])
            self.assertEqual(base64.b64decode(shot["shot"].split(",")[1]),
                             (emu / "preferences-ko-sd" / (name.replace("-en", "-ko") + ".png")).read_bytes())
            self.assertEqual(base64.b64decode(shot["en"]["shot"].split(",")[1]),
                             (emu / "preferences-sd" / f"{name}.png").read_bytes())
        for i, grid in enumerate(data["englishGrid"]):
            name = f"grid{i+1}.png" if i else "grid.png"
            self.assertEqual(base64.b64decode(data["grids"][i].split(",")[1]), (frames / name).read_bytes())
            self.assertEqual(base64.b64decode(grid.split(",")[1]), (emu / "english-sd" / name).read_bytes())
        for theme in data["themes"]:
            for (event, _), clip in zip(gallery.EFFECTS, theme["clips"], strict=True):
                self.assertEqual(base64.b64decode(clip.split(",")[1]),
                                 (emu / "chimes-sd" / f"{theme['key']}-{event}.wav").read_bytes())
            self.assertNotEqual(theme["frames"][0], theme["en"]["frames"][0])
            for lang, shots in ((theme, frames), (theme["en"], emu / "english-sd")):
                self.assertTrue(lang["note"])
                self.assertEqual(len(lang["motion"]), 6)
                for i, img in enumerate(lang["motion"], 1):
                    self.assertEqual(base64.b64decode(img.split(",")[1]),
                                     (shots / f"{theme['key']}-motion{i}.png").read_bytes())
                for (suffix, _), img in zip(gallery.VIEWS, lang["frames"], strict=True):
                    file = theme["key"] + ("-" + suffix if suffix else "") + ".png"
                    self.assertEqual(base64.b64decode(img.split(",")[1]), (shots / file).read_bytes())
        for target in (frames / "grid.png", frames / "studio-motion6.png",
                       emu / "chimes-sd/stride-open.wav", emu / "preferences-sd/saver-track.png",
                       emu / "preferences-ko-sd/actions-ko.png", emu / "english-sd/stride.png",
                       frames / "berry-menu.png", emu / "english-sd/ion-menu.png",
                       emu / "preferences-ko-sd/cycle-ko.png", emu / "preferences-sd/cycle-en.png",
                       emu / "display-slot/Play-0001.csv",
                       emu / "player-files.sha256", emu / "summary.txt"):
            good = target.read_bytes()
            target.write_bytes(good[:-15] if target.suffix in (".png", ".wav") else b"stale")
            with self.assertRaises(SystemExit):
                gallery.render_gallery(self.root, self.version, self.digests)
            self.assertEqual(body, output.read_text(encoding="utf8"))
            target.write_bytes(good)


DS_VERSION = "9.8.7-alpha.3"
DS_SHOTS = [f"images/ds-shot{i}.png" for i in range(1, 24)]
DS_NOTICE_FILES = {  # source path: package path, or None when the DS edition must leave it out
    "distribution/licenses/toolchain/libnds-LICENSE.txt": "licenses/toolchain/libnds-LICENSE.txt",
    "distribution/licenses/toolchain/SOURCES.md": "licenses/toolchain/SOURCES.md",
    "player/fonts/Galmuri-OFL.txt": "licenses/fonts/Galmuri-OFL.txt",
    "player/codecs/helix/RPSL.txt": "licenses/codecs/helix/RPSL.txt",
    "player/codecs/drflac/LICENSE.txt": "licenses/codecs/drflac/LICENSE.txt",
    "player/codecs/helix_aac/README.md": "licenses/codecs/helix_aac/README.txt",
    "player/codecs/vpx/LICENSE": None,
    "player/codecs/opus/COPYING": "licenses/codecs/opus/COPYING",
    "distribution/licenses/TJpgDec.txt": "licenses/TJpgDec.txt",
    "distribution/licenses/kjmp2.txt": "licenses/kjmp2.txt",
    "player/codecs/kjmp2/README.md": "licenses/codecs/kjmp2/README.txt",
    "player/codecs/plmpeg/README.md": "licenses/codecs/plmpeg/README.txt",
    "player/codecs/wuffs/LICENSE-MIT": "licenses/codecs/wuffs/LICENSE-MIT",
    **{f"player/formats.twl/{name}/LICENSE": f"licenses/formats.twl/{name}/LICENSE"
       for name in ("alac", "ape", "gme", "midi", "vgm", "wma", "wv", "xmp")},
    "player/formats.twl/sid/README.md": "licenses/formats.twl/sid/README.txt",
}


CODEC_FILES = {f"{name}.bin": b"DSC1\x12\x34\x56\x78" + name.encode() * 9 for name in check_ds.CODECS}


def ds_rom(version=DS_VERSION, unit=0, area=15, name=b"Default (No interface)", io=b"DLDI",
           stubs=1, title=("DS Fliptune", "Music player"), notice=True, codecs=None, icon=None):
    """A small header-valid NTR image with the fields the package check reads."""
    arm9, size = 0x4000, 0x200 + (1 << 15)
    banner = arm9 + size
    rom = bytearray(banner + 0x23C0 + 0x200)
    rom[:16] = b"HOMEBREW\0\0\0\0####"
    rom[0x12] = unit
    struct.pack_into("<4I", rom, 0x20, arm9, 0x02000800, 0x02000000, size)
    struct.pack_into("<I", rom, 0x68, banner)
    stub = (check_ds.DLDI_MAGIC + bytes([1, 14, 0, area]) + name.ljust(48, b"\0") +
            struct.pack("<8I", 0x02000b00, 0x02000b88, 0, 0, 0, 0, 0, 0) + io)
    for i in range(stubs):
        at = arm9 + 0x100 + i * 0x1000
        rom[at:at + len(stub)] = stub
    rom[banner:banner + 2] = b"\x01\x00" if icon == "still" else b"\x03\x01"
    for slot in range(8):
        text = "\n".join((*title, "v" + version)).encode("utf-16le")
        at = banner + 0x240 + 256 * slot
        rom[at:at + len(text)] = text
    # Two pictures in turn, the first of them also as the still icon
    rom[banner + 0x20:banner + 0x220] = rom[banner + 0x1240:banner + 0x1440] = b"\x11" * 512
    rom[banner + 0x1440:banner + 0x1640] = b"\x22" * 512
    steps = {"one": (0x000A, 0x000A), "other": (0x010A, 0x000A), "stop": (0x000A, 0x010A, 0x0100)}
    struct.pack_into("<3H", rom, banner + 0x2340, *(steps.get(icon, (0x000A, 0x010A)) + (0,))[:3])
    for place, start, end in (2, 0x20, 0x840), (4, 0x20, 0x940), (6, 0x20, 0xA40), (8, 0x1240, 0x23C0):
        struct.pack_into("<H", rom, banner + place, check_ds.crc16(rom[banner + start:banner + end]))
    if icon == "damaged":
        rom[banner + 0x1500] ^= 1
    tail = f"DS Fliptune {version}\0".encode()
    if notice:
        tail += b"Helix DNA Client technology included.\0RPSL 1.0 source: Source.zip in DS Fliptune\0"
    rom[banner + 0x23C0:banner + 0x23C0 + len(tail)] = tail
    # A root folder with "codecs" in it, then the table of the files' places
    codecs = CODEC_FILES if codecs is None else codecs
    inner = b"".join(bytes([len(name)]) + name.encode() for name in codecs) + b"\0"
    names = struct.pack("<IHHIHH", 16, 0, 2, 16 + 10, 0, 0xF000) + b"\x86codecs\x01\xF0\0" + inner
    start, places, bodies = len(rom) + len(names) + 8 * len(codecs), b"", b"".join(codecs.values())
    for body in codecs.values():
        places += struct.pack("<2I", start, start + len(body))
        start += len(body)
    struct.pack_into("<4I", rom, 0x40, len(rom), len(names), len(rom) + len(names), len(places))
    rom += names + places + bodies
    struct.pack_into("<H", rom, 0x15E, check_ds.crc16(rom[:0x15E]))
    return bytes(rom)


class DsPackage(unittest.TestCase):
    """DS-only packaging from disposable fixtures. Never reads artifacts/music."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.src = Path(folder.name) / "src"
        self.out = Path(folder.name) / "music"
        self.archive = self.out / ws.ds_name(DS_VERSION)
        files = {
            "player/ntr/version.h": f'#pragma once\n#define APP_VERSION "{DS_VERSION}"\n',
            "distribution/DS-START.txt": f"DS Fliptune {DS_VERSION}  /  DS · DS Lite\nRead DS-Music.md\n",
            "distribution/CREDITS.md": "# Credits\n",
            "LICENSE": "RPSL test text\n",
            "NOTICE.txt": "Notice test text\n",
            "docs/DSi-Music/Guide.md": "DSi guide, not packaged\n",
            "docs/DSi-Music/DS.md": f"# DS Fliptune · DS / DS Lite · {DS_VERSION}\n\n"
                                    "[Download](https://example.invalid/releases)\n\n" +
                                    "".join(f"![shot]({shot})\n" for shot in DS_SHOTS) +
                                    f"\nAgain: ![first]({DS_SHOTS[0]})\n",
        }
        for path in ws.DS_EXTRAS.values():
            files[path] = "NTR extra " + path
        for path in DS_NOTICE_FILES:
            files[path] = f"license text of {path}\n"
        for path, text in files.items():
            self.write(self.src / path, text.encode())
        for shot in [*DS_SHOTS, "images/ds-unused.png", "images/pc-player.png"]:
            self.write(self.src / "docs/DSi-Music" / shot, ws.PNG + shot.encode())
        self.notices = self.src / "distribution/rom-notices.sha256"
        self.notices.write_bytes("".join(
            f"{ws.digest_file(self.src / path)}  {path}\n" for path in DS_NOTICE_FILES).encode())
        self.put_rom(ds_rom())
        for private in ("ds/emulator/summary.txt", "ds/arm9.elf", "ds/dldi/driver.dldi"):
            self.write(self.out / private, b"test-only sentinel")

    @staticmethod
    def write(path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def put_rom(self, data):
        self.write(self.out / "ds/ds_music.nds", data)
        for name, body in CODEC_FILES.items():
            self.write(self.out / "ds/codecs" / name, body)
        self.list_rom()

    def list_rom(self):
        (self.out / "ds/ds_music.sha256").write_bytes("".join(
            f"{ws.digest_file(self.out / 'ds' / name)}  {name}\n"
            for name in ("ds_music.nds", *(f"codecs/{file}" for file in CODEC_FILES))).encode())

    def refused(self, pattern=None):
        with self.assertRaisesRegex(SystemExit, pattern or ""):
            ws.stage_ds(self.out, self.src)

    def test_ds_only_package(self):
        # A ROM alone needs neither DSi files nor the screenshots that come later.
        shot = self.src / "docs/DSi-Music" / DS_SHOTS[2]
        image = shot.read_bytes()
        shot.unlink()
        ws.check_artifacts(self.out, self.src)
        self.refused("unsafe package input")
        self.assertFalse(self.archive.exists())
        shot.write_bytes(image)
        ws.stage_ds(self.out, self.src)
        known = self.archive.read_bytes()
        ws.stage_ds(self.out, self.src)
        self.assertEqual(self.archive.read_bytes(), known)
        self.assertEqual((self.out / (self.archive.name + ".sha256")).read_text("ascii"),
                         f"{ws.digest_file(self.archive)}  {self.archive.name}\n")
        notices = {dest: src for src, dest in DS_NOTICE_FILES.items() if dest}
        expect = {"roms/ds_music.nds": self.out / "ds/ds_music.nds",
                  **{f"_dsmusic/codecs/{name}": self.out / "ds/codecs" / name for name in CODEC_FILES},
                  "START.txt": self.src / "distribution/DS-START.txt",
                  "DS-Music.md": self.src / "docs/DSi-Music/DS.md",
                  **{shot: self.src / "docs/DSi-Music" / shot for shot in DS_SHOTS},
                  "LICENSE.txt": self.src / "LICENSE", "NOTICE.txt": self.src / "NOTICE.txt",
                  "CREDITS.md": self.src / "distribution/CREDITS.md",
                  **{dest: self.src / src for dest, src in ws.DS_EXTRAS.items()},
                  **{dest: self.src / src for dest, src in notices.items()}}
        with zipfile.ZipFile(self.archive) as z:
            self.assertCountEqual(z.namelist(), expect)
            self.assertEqual(z.namelist()[0], "roms/ds_music.nds")
            for dest, source in expect.items():
                self.assertEqual(z.read(dest), source.read_bytes(), dest)
        self.assertEqual(sorted(p.name for p in self.out.iterdir()),
                         sorted(["ds", self.archive.name, self.archive.name + ".sha256"]))
        ws.check_artifacts(self.out, self.src)
        with zipfile.ZipFile(self.archive, "a") as z:
            z.writestr("roms/driver.dldi", b"extra")
        with self.assertRaises(SystemExit):
            ws.check_artifacts(self.out, self.src)
        # A regenerated checksum must not allow extra files either.
        (self.out / (self.archive.name + ".sha256")).write_bytes(
            f"{ws.digest_file(self.archive)}  {self.archive.name}\n".encode())
        with self.assertRaisesRegex(SystemExit, "inventory"):
            ws.check_artifacts(self.out, self.src)

    def test_refuse_wrong_rom(self):
        self.archive.parent.mkdir(exist_ok=True)
        self.archive.write_bytes(b"last good package")
        for rom, reason in [
            (ds_rom(unit=3), "unit code"),
            (ds_rom(area=14), "32 KiB"),
            (ds_rom(name=b"R4 driver", io=b"R4TF"), "patched"),
            (ds_rom(stubs=2), "exactly one DLDI"),
            (ds_rom(stubs=0), "exactly one DLDI"),
            (ds_rom(version="9.8.6"), "program version"),
            (ds_rom(title=("DSi Fliptune", "Player / USB / Wi-Fi")), "DS title"),
            (ds_rom(icon="still"), "moving DS icon"),
            (ds_rom(icon="damaged"), "DS icon CRC of 0x1240"),
            (ds_rom(icon="one"), "does not move"),
            (ds_rom(icon="other"), "not the first picture"),
            (ds_rom(icon="stop"), "does not repeat"),
            (ds_rom(notice=False), "notice"),
            (ds_rom(codecs={}), "decoder files"),
            (ds_rom(codecs={k: v for k, v in CODEC_FILES.items() if k != "xmp.bin"}), "decoder files"),
            (ds_rom(codecs={**CODEC_FILES, "wv.bin": b"DSC1other build"}), "different builds"),
            (ds_rom()[:0x100], "truncated"),
            (ds_rom()[:0x15E] + b"\0\0" + ds_rom()[0x160:], "header CRC"),
        ]:
            self.put_rom(rom)
            self.refused(reason)
            with self.assertRaisesRegex(SystemExit, reason):
                ws.check_artifacts(self.out, self.src)
        self.assertEqual(self.archive.read_bytes(), b"last good package")

    def test_refuse_rom_manifest(self):
        good = (self.out / "ds/ds_music.sha256").read_bytes()
        digest = good.split()[0]
        self.write(self.out / "ds/codecs/wv.bin", b"not the one in the ROM")
        self.refused("changed")
        self.list_rom()
        self.refused("differs from the one in the ROM")
        self.put_rom(ds_rom())
        for manifest in (b"", good * 2, good + digest + b"  ds_music2.nds\n",
                         good.replace(b"ds_music.nds", b"../ds/ds_music.nds"), good.replace(digest, b"0" * 64)):
            (self.out / "ds/ds_music.sha256").write_bytes(manifest)
            self.refused()
        (self.out / "ds/ds_music.sha256").unlink()
        self.refused("Missing build manifest")
        self.put_rom(ds_rom())
        (self.out / "ds/ds_music.nds").write_bytes(ds_rom(version="9.8.6"))
        self.refused("changed")
        (self.out / "ds/ds_music.nds").unlink()
        self.refused("changed")
        self.assertFalse(self.archive.exists())

    def test_refuse_documents(self):
        guide = self.src / "docs/DSi-Music/DS.md"
        start = self.src / "distribution/DS-START.txt"
        shot = self.src / "docs/DSi-Music" / DS_SHOTS[3]
        for target, change, reason in [
            (start, lambda b: b.replace(DS_VERSION.encode(), b"9.8.6"), "DS-START"),
            (guide, lambda b: b.replace(DS_VERSION.encode(), b"9.8.6"), "DS.md does not name"),
            (guide, lambda b: b + b"[guide](Guide.md)\n", "Unexpected local link"),
            (guide, lambda b: b + b"![pc](images/pc-player.png)\n", "Unexpected local link"),
            (guide, lambda b: b + b"![up](../ds-shot1.png)\n", "Unexpected local link"),
            (guide, lambda b: b + b"![more](images/ds-unused.png)\n", "23 DS screenshots"),
            (guide, lambda b: b.replace(DS_SHOTS[5].encode(), DS_SHOTS[4].encode()), "23 DS screenshots"),
            (shot, lambda b: b"GIF89a" + b, "Not a PNG"),
            (shot, None, "unsafe package input"),
            (self.src / "player/codecs/helix/RPSL.txt", lambda b: b + b"changed", "Upstream notice changed"),
            (self.src / "distribution/licenses/TJpgDec.txt", None, "unsafe package input"),
            (self.src / "player/codecs/drflac/LICENSE.txt", None, "unsafe package input"),
            (self.notices, lambda b: b + b"0" * 64 + b"  player/codecs/../../LICENSE\n", "Malformed"),
            (self.notices, lambda b: b"".join(line for line in b.splitlines(True) if b"/drflac/" not in line),
             "Missing DS notice folder"),
            (self.src / "LICENSE", None, "unsafe package input"),
            (self.src / "player/ntr/version.h", lambda b: b.replace(b"APP_VERSION", b"APP_NAME"), "APP_VERSION"),
        ]:
            original = target.read_bytes()
            if change:
                target.write_bytes(change(original))
            else:
                target.unlink()
            self.refused(reason)
            target.write_bytes(original)
        ws.stage_ds(self.out, self.src)

    def test_refuse_symlink_input(self):
        link = self.src / "docs/DSi-Music" / DS_SHOTS[0]
        link.unlink()
        try:
            os.symlink(self.src / "docs/DSi-Music/images/ds-unused.png", link)
        except OSError:
            self.skipTest("symbolic links need extra rights on this machine")
        self.refused("unsafe package input")

    def test_dsi_checks_stay_strict(self):
        # Any DSi output next to the DS build still requires the full DSi checks.
        ws.stage_ds(self.out, self.src)
        dsi = mock.patch.object(ws, "check_dsi_artifacts", side_effect=SystemExit("DSi checked"))
        for stray in ("dsi_music.nds", "dsi_music.sha256", "player-files.sha256", "themes/aqua/theme.ini",
                      "PC/DSi-Music.exe", "DSi-Music-9.8.7-alpha.3-SD.zip", "experiments/wifi/dsi_music_wifi.nds",
                      "tmp_unfinished/DSi-Music-9.8.7-alpha.3.zip"):
            self.write(self.out / stray, b"stray")
            with dsi, self.assertRaisesRegex(SystemExit, "DSi checked"):
                ws.check_artifacts(self.out, self.src)
            if "/" in stray:
                shutil.rmtree(self.out / Path(stray).parts[0])
            else:
                (self.out / stray).unlink()
            with dsi:
                ws.check_artifacts(self.out, self.src)
        # Without DS outputs the DSi checks run as before.
        shutil.rmtree(self.out / "ds")
        for name in (self.archive.name, self.archive.name + ".sha256"):
            (self.out / name).unlink()
        with self.assertRaisesRegex(SystemExit, "Missing build manifest"):
            ws.check_artifacts(self.out, self.src)

    def test_repository_ds_inputs(self):
        # The DS subset keeps the names and bytes of the same notices in the DSi packages.
        full = ws.rom_notices({})
        subset = ws.rom_notices({}, prefixes=ws.DS_NOTICES)
        self.assertEqual(subset, {k: v for k, v in full.items() if k.startswith(ws.DS_NOTICES)})
        for prefix in ws.DS_NOTICES:
            self.assertTrue(any(name.startswith(prefix) for name in subset), prefix)
        self.assertTrue({"licenses/codecs/helix/RPSL.txt", "licenses/codecs/drflac/LICENSE.txt",
                         "licenses/fonts/Galmuri-OFL.txt", "licenses/toolchain/SOURCES.md"} <= set(subset))
        self.assertFalse(any("/vpx/" in n or "/h264bsd/" in n for n in subset))
        images = ws.ds_images((ws.VAULT / "DS.md").read_text("utf8"))
        self.assertEqual(len(images), ws.DS_SHOTS)
        self.assertTrue(all(re.fullmatch(r"images/ds-[a-z0-9-]+\.png", image) for image in images))
        self.assertTrue((ws.DIST / "DS-START.txt").read_text("utf8").startswith(f"DS Fliptune {ws.app_version()} "))


if __name__ == "__main__":
    with redirect_stdout(StringIO()):
        unittest.main()
