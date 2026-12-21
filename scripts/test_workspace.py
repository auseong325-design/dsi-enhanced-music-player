"""Check local staging and offline gallery boundaries with disposable files."""
import base64
from contextlib import redirect_stdout
import hashlib
from io import StringIO
import json
from pathlib import Path
import re
import shutil
import tempfile
import unittest
import zipfile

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
            self.assertEqual(base64.b64decode(encoded.split(",")[1]), (folder / (name + ".png")).read_bytes())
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
        self.assertEqual(base64.b64decode(data["grid"].split(",")[1]), (frames / "grid.png").read_bytes())
        self.assertEqual(base64.b64decode(data["grid2"].split(",")[1]), (frames / "grid2.png").read_bytes())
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
            name = ("grid.png", "grid2.png")[i]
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


if __name__ == "__main__":
    with redirect_stdout(StringIO()):
        unittest.main()
