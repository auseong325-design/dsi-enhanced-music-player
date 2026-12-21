"""Local player workspace. Standard and experimental builds have separate outputs."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import quote
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VAULT = ROOT / "docs" / "DSi-Music"
BACKUP = ROOT / ".local" / "legacy-v0.23.0"
SNAPSHOT = (ROOT / "BUILD.md").is_file() and not (VAULT / "Resume.md").exists()


def run(*args):
    subprocess.run(args, check=True, cwd=ROOT)


def resume():
    print((VAULT / "Resume.md").read_text(encoding="utf8"), flush=True)
    run("git", "log", "-3", "--oneline", "--decorate")
    run("git", "status", "--short", "--branch")
    run("git", "diff", "--stat")
    run("git", "diff", "--cached", "--stat")
    log = ROOT / "artifacts/music/build-player.log"
    if log.is_file():
        print("Last build log (check freshness):")
        print("\n".join(log.read_text(encoding="utf8", errors="replace").splitlines()[-5:]))


def digest_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify_manifest(folder, name, expected):
    """Only accept the explicitly named build files under their output root."""
    manifest = folder / name
    if not manifest.is_file():
        raise SystemExit(f"Missing build manifest: {manifest}")
    pending = set(expected)
    digests = {}
    for line in manifest.read_text(encoding="utf8").splitlines():
        m = re.fullmatch(r"([a-f0-9]{64})  (.+)", line)
        if not m or m[2] not in pending:
            raise SystemExit(f"Unexpected or duplicate entry in {manifest.name}")
        filename = m[2]
        pending.remove(filename)
        digests[filename] = m[1]
        path = folder / filename
        if (not path.is_file() or not path.resolve().is_relative_to(folder.resolve()) or
                digest_file(path) != m[1]):
            raise SystemExit(f"Build file missing or changed: {path}")
    if pending:
        raise SystemExit(f"Manifest {manifest.name} is missing {sorted(pending)}")
    return digests


def check_standard(outputs):
    rom = outputs / "dsi_music.nds"
    standalone = {"dsi_music.nds"}
    theme_ids = (ROOT / "player/tools/themes.txt").read_text("ascii").splitlines()
    # The player lists up to 32 installed packs (MAX_SKINS in skin.c).
    if (not 1 <= len(theme_ids) <= 32 or len(set(theme_ids)) != len(theme_ids) or
            any(not re.fullmatch("[a-z][a-z0-9_]{0,30}", name) for name in theme_ids)):
        raise SystemExit("Invalid theme list")
    themes = {f"themes/{theme}/theme.{ext}" for theme in theme_ids
              for ext in ("ini", "pak")}
    single = verify_manifest(outputs, "dsi_music.sha256", standalone)
    digests = verify_manifest(outputs, "player-files.sha256", standalone | themes)
    if single[rom.name] != digests[rom.name]:
        raise SystemExit("ROM digest changed between manifests")
    run(sys.executable, "scripts/check_rom.py", str(rom))
    version = re.search(r'^#define APP_VERSION "([0-9][0-9.a-z-]+)"$',
                        (ROOT / "player/arm9/source/app.h").read_text("utf8"), re.M)
    binary = rom.read_bytes()
    if not version or f"DSi Music {version[1]} unified ".encode() not in binary:
        raise SystemExit("Expected the integrated player with USB and Wi-Fi")
    for height in (12, 16):
        table = (ROOT / f"player/arm9/data/font{height}.bin").read_bytes()
        if binary.count(table) != 1:
            raise SystemExit(f"Missing or duplicated {height}px screen font in the integrated player")
    if b"Helix DNA Client technology included." not in binary or b"RPSL 1.0 source:" not in binary:
        raise SystemExit("Missing embedded RPSL notice")
    if (ROOT / "player/codecs/xvid").exists() or b"Xvid Core" in binary:
        raise SystemExit("Unexpected Xvid implementation")
    banner = int.from_bytes(binary[0x68:0x6c], "little")
    if binary[banner:banner + 2] != b"\x03\x01" or banner + 0x23c0 > len(binary):
        raise SystemExit("Expected DSi banner with Korean and English titles")
    for language in range(8):
        start = banner + 0x240 + language * 256
        title = binary[start:start + 256].decode("utf-16le").rstrip("\0").splitlines()
        if title != ["DSi Music", "Player / USB / Wi-Fi", "v" + version[1]]:
            raise SystemExit(f"Unexpected title in language slot {language}")
    print(f"Checked unified ROM and {len(theme_ids)} themes:", digests[rom.name])
    return version[1], digests


def sd_entries(digests):
    return {("_dsimusic/" if src.startswith("themes/") else "roms/") + src: src
            for src in sorted(digests)}


def verify_archive(archive, entries):
    try:
        with zipfile.ZipFile(archive) as z:
            if z.namelist() != list(entries):
                raise SystemExit(f"Unexpected {archive.name} archive inventory")
            for dest, (src, digest) in entries.items():
                with z.open(dest) as source:
                    actual = hashlib.file_digest(source, 'sha256').hexdigest()
                if actual != digest:
                    raise SystemExit(f"Archive readback failed: {src.name}")
    except zipfile.BadZipFile as error:
        raise SystemExit(f"Corrupt archive: {archive}") from error
    return digest_file(archive)


def stage_archive(outputs, name, entries):
    """Only the listed paths can enter a local package. Check before replacing it."""
    with tempfile.TemporaryDirectory(dir=outputs) as tmp:
        archive = Path(tmp) / name
        with zipfile.ZipFile(archive, "x") as z:
            for dest, (src, _) in entries.items():
                info = zipfile.ZipInfo(dest)  # fixed timestamp
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                info.compress_type = zipfile.ZIP_STORED if dest.endswith('.exe') else zipfile.ZIP_DEFLATED
                with src.open('rb') as source, z.open(info, 'w') as out:
                    shutil.copyfileobj(source, out, 1024 * 1024)
        digest = verify_archive(archive, entries)
        manifest = Path(tmp) / (name + ".sha256")
        manifest.write_bytes(f"{digest}  {name}\n".encode("ascii"))
        os.replace(archive, outputs / name)
        os.replace(manifest, outputs / manifest.name)
    print(f"Verified {len(entries)} files in {name}: {digest}")


def sd_inventory(outputs, digests):
    return {dest: (outputs / key, digests[key]) for dest, key in sd_entries(digests).items()}


def stage_sd(outputs):
    version, digests = check_standard(outputs)
    stage_archive(outputs, f"DSi-Music-{version}-SD.zip", sd_package(outputs, digests))


LINK_NOTICES = ("DSWifi-LICENSE.txt", "lwip-LICENSE.txt", "DSWifi-Mbed-TLS-LICENSE.txt", "Mbed-TLS-LICENSE.txt")
PC_NOTICES = ("DotNet-LICENSE.txt", "WindowsDesktop-LICENSE.txt", "DotNet-THIRD-PARTY-NOTICES.txt")
PC_NAME = "DSi-Music.exe"
DIST = ROOT / "distribution"


def add_text(entries, dest, path, base=ROOT):
    if (dest in entries or path.is_symlink() or not path.is_file()
            or not path.resolve().is_relative_to(base.resolve())):
        raise SystemExit(f"Missing, duplicated or unsafe package input: {dest}")
    entries[dest] = (path, digest_file(path))


def player_documents(outputs):
    entries = {}
    add_text(entries, "LICENSE.txt", ROOT / "LICENSE")
    add_text(entries, "NOTICE.txt", ROOT / "NOTICE.txt")
    for name in ("QuickStart.ko.md", "QuickStart.en.md", "CREDITS.md"):
        add_text(entries, name, DIST / name)
    for dest, path in [("USB-NOTICE.txt", "usb/NOTICE"), ("LICENSE.dspico.txt", "usb/LICENSE.dspico.txt"),
                       ("WiFi-NOTICE.txt", "wifi/NOTICE")]:
        add_text(entries, "licenses/" + dest, ROOT / "player/experiments" / path)
    for name in LINK_NOTICES:
        add_text(entries, "licenses/" + name, outputs / name, outputs)
    # An explicit, hashed list excludes local files accidentally left in the source tree.
    for line in (DIST / "rom-notices.sha256").read_text("ascii").splitlines():
        spec = re.fullmatch(r"([0-9a-f]{64})  (player/|distribution/licenses/)([A-Za-z0-9_./-]+)", line)
        if not spec or any(s in ("", ".", "..") for s in spec[3].split("/")):
            raise SystemExit("Malformed ROM notice list")
        dest = "licenses/" + spec[3]
        # The component notes contain paths relative to the source tree. Keep
        # their exact text in a binary package without creating dead hyperlinks.
        if spec[3].startswith("codecs/") and dest.endswith(".md"):
            dest = dest[:-3] + ".txt"
        add_text(entries, dest, ROOT / spec[2] / spec[3])
        if entries[dest][1] != spec[1]:
            raise SystemExit(f"Upstream notice changed: {dest}")
    return entries


def sd_package(outputs, digests):
    entries = sd_inventory(outputs, digests)
    entries.update(player_documents(outputs))
    add_text(entries, "START.txt", DIST / "SD-START.txt")
    return entries


def desktop_inventory(outputs, digests):
    pc = outputs / "PC"
    value = verify_manifest(pc, PC_NAME + ".sha256", {PC_NAME})[PC_NAME]
    exe = pc / PC_NAME
    # Reject a legacy helper renamed to the launcher even when checksums were regenerated.
    import mmap
    with exe.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as pe:
        if (pe[:2] != b"MZ" or any(pe.find(token) < 0 for token in
                (b"DSi-Music.runtimeconfig.json", b"DSi-Music.dll", b"DSiMusic.Converter.dll", b"DSiMusic.Usb.dll"))
                or pe.find(b"DesktopTests.dll") >= 0):
            raise SystemExit("Expected the integrated desktop application")
    inputs = (pc / (PC_NAME + ".inputs")).read_text("ascii").splitlines()
    if (len(inputs) != 2 or inputs[0] != digest_file(outputs / "player-files.sha256") + "  player-files.sha256"
            or inputs[1] != "external-converter"):
        raise SystemExit("Rebuild desktop with the current player and theme packs")
    entries = {"SD/" + dest: item for dest, item in sd_inventory(outputs, digests).items()}
    entries["PC/" + PC_NAME] = (exe, value)
    entries.update(player_documents(outputs))
    # Deliberately do not walk a machine's PC directory or SD card.
    for dest, path in [
        ("START.txt", ROOT / "scripts/desktop-guide.txt"),
        ("Desktop.md", VAULT / "Desktop.md"),
        ("Media.ko.txt", ROOT / "scripts/media-guide.ko.txt"),
        *((f"images/{name}.png", VAULT / f"images/{name}.png") for name in
          ("pc-themes", "pc-mini", "pc-player", "pc-library", "pc-search", "pc-link", "pc-usb",
           "wifi-menu", "wifi-panel", "usb-start")),
        *(("licenses/" + name, pc / name) for name in PC_NOTICES),
        ("PC/Install-Converter.cmd", ROOT / "scripts/Install-Converter.cmd"),
        ("PC/Converter/requirements.txt", ROOT / "scripts/requirements-media.txt"),
        ("PC/Converter/prepare_media.py", ROOT / "scripts/prepare_media.py"),
        ("PC/Converter/prepare_documents.py", ROOT / "scripts/prepare_documents.py"),
    ]:
        add_text(entries, dest, path, outputs if path.is_relative_to(outputs) else ROOT)
    return entries


def stage_desktop(outputs):
    version, standard = check_standard(outputs)
    stage_archive(outputs, f"DSi-Music-{version}.zip", desktop_inventory(outputs, standard))


def check_artifacts(outputs):
    version, digests = check_standard(outputs)
    name = f"DSi-Music-{version}-SD.zip"
    if (outputs / name).exists() or (outputs / (name + ".sha256")).exists():
        verify_manifest(outputs, name + ".sha256", {name})
        entries = sd_package(outputs, digests)
        digest = verify_archive(outputs / name, entries)
        print(f"Checked {len(entries)} SD package entries:", digest)
    name = f"DSi-Music-{version}.zip"
    if (outputs / name).exists() or (outputs / (name + ".sha256")).exists():
        verify_manifest(outputs, name + ".sha256", {name})
        digest = verify_archive(outputs / name, desktop_inventory(outputs, digests))
        print("Checked integrated desktop and SD archive:", digest)
    for kind in ("teak", "usb", "wifi"):
        folder = outputs / "experiments" / kind
        if not folder.is_dir():
            continue
        stem = f"dsi_music_{kind}"
        verify_manifest(folder, f"{stem}.sha256", {f"{stem}.nds"})
        run(sys.executable, "scripts/check_rom.py", str(folder / f"{stem}.nds"))
        print(f"Checked {kind} ROM:", (folder / f"{stem}.sha256").read_text().split()[0])


def check():
    docs = sorted(VAULT.glob("*.md"))
    extra = [ROOT / "BUILD.md", ROOT / "README.en.md", ROOT / "CHANGELOG.md"] if SNAPSHOT else [ROOT / "AGENTS.md"]
    for path in [*extra, ROOT / "README.md", *docs, *DIST.glob("*.md")]:
        body = path.read_text(encoding="utf8")
        if body.count("```") % 2:
            raise SystemExit(f"Unclosed fence in {path.name}")
        for dest in re.findall(r"\]\(([^)#]+)", body):
            if "://" not in dest and not (path.parent / dest).exists():
                raise SystemExit(f"Missing link in {path.name}: {dest}")
    if not SNAPSHOT:
        state = (VAULT / "Resume.md").read_text(encoding="utf8")
        for section in ("현재 목표", "확인한 결과", "다음 행동"):
            if not re.search(rf"^## {section}\s*\n[^#\s]", state, re.M):
                raise SystemExit(f"Missing state: {section}")
        if (VAULT / "Design.md").read_text(encoding="utf8").count("```mermaid") < 2:
            raise SystemExit("Missing player diagrams")
        run("git", "rev-parse", "--verify", "legacy/v0.23.0^{commit}")
    if not SNAPSHOT or (ROOT / ".git").exists():
        run("git", "diff", "--check")
        run("git", "diff", "--cached", "--check")
    outputs = ROOT / "artifacts/music"
    if outputs.exists():
        check_artifacts(outputs)
    print(f"OK: {len(docs)} notes, links and applicable source checks")


def verify_backup():
    manifest = (BACKUP / "SHA256SUMS").read_text(encoding="utf8").splitlines()
    with zipfile.ZipFile(BACKUP / "baseline.zip") as archive:
        if not manifest or len(archive.namelist()) != len(manifest):
            raise SystemExit("Invalid backup inventory")
        for row in manifest:
            digest, name = row.split("  ", 1)
            if hashlib.sha256(archive.read(name)).hexdigest() != digest:
                raise SystemExit(f"Backup mismatch: {name}")
    print(f"OK: {len(manifest)} original files verified")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    private = () if SNAPSHOT else ("resume", "open", "backup-check")
    parser.add_argument("action", choices=(*private, "check", "build", "rust", "teak", "usb", "reproduce",
                                          "emulate", "emulate-video", "emulate-media", "emulate-formats", "emulate-labs", "emulate-all",
                                          "emulate-usb", "emulate-usb-local", "desktop", "emulate-teak-dma", "stage", "stage-desktop", "gallery",
                                          "wifi", "test-wifi", "test-desktop", "emulate-wifi", "emulate-wifi-local", "reproduce-desktop"))
    action = parser.parse_args().action
    if action == "resume":
        resume()
    elif action == "check":
        check()
    elif action == "backup-check":
        verify_backup()
    elif action == "gallery":
        from gallery import render_gallery
        outputs = ROOT / "artifacts/music"
        render_gallery(outputs, *check_standard(outputs))
    elif action == "stage-desktop":
        stage_desktop(ROOT / "artifacts/music")
    elif action in ("desktop", "reproduce-desktop"):
        run(sys.executable, "scripts/build_desktop.py", *(["--compare"] if action == "reproduce-desktop" else []))
    elif action == "test-desktop":
        run(sys.executable, "scripts/test_desktop.py")
    elif action == "stage":
        stage_sd(ROOT / "artifacts/music")
    elif action == "open":
        uri = "obsidian://open?path=" + quote(str(VAULT / "Home.md"), safe="")
        if os.name == "nt":
            os.startfile(uri)
        else:
            run("xdg-open", uri)
    else:
        script = "scripts/check_rust_arm9.sh" if action == "rust" else "scripts/build_player.sh"
        prefix = ["wsl.exe", "-d", "Ubuntu", "--exec"] if os.name == "nt" else []
        if action.startswith("emulate"):
            flavor = {"emulate": "spu", "emulate-video": "video", "emulate-media": "media", "emulate-formats": "formats",
                      "emulate-labs": "labs", "emulate-all": "all",
                      "emulate-usb": "usb", "emulate-usb-local": "usb-local",
                      "emulate-wifi": "wifi", "emulate-wifi-local": "wifi-local",
                      "emulate-teak-dma": "teak-dma"}[action]
            run(*prefix, "bash", "scripts/test_melonds.sh", flavor)
        elif action == "reproduce":
            run(*prefix, "bash", "scripts/reproduce_player.sh")
        elif action == "test-wifi":
            run(*prefix, "bash", "scripts/test_wifi.sh")
        elif action in ("teak", "usb", "wifi"):
            run(*prefix, "bash", "scripts/build_experiment.sh", action)
        else:
            run(*prefix, "bash", script)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        sys.exit(e.returncode)
