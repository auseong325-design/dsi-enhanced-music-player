"""Build an offline viewer from the standard ROM's two-screen captures."""
import base64
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import wave
import zlib

from analyze_log import COUNTERS, display_windows, parse

VIEWS = (("", "재생"), ("lyrics", "가사"), ("spectrum", "분석"), ("eq", "EQ"), ("settings", "설정"), ("menu", "X 메뉴"))
EFFECTS = (("move", "이동"), ("open", "열기"), ("back", "뒤로"), ("apply", "적용"))
GUIDE = (
    ("sound-en", "소리", "효과음은 기본적으로 곡이 멈췄을 때 들립니다. 재생 중에도 들으려면 약이나 보통을 고르세요."),
    ("display-en", "화면", "화면 탭에서 테마와 밝기를 바꾸고, 화면 보호기에서 보기를 누르면 미리 볼 수 있습니다."),
    ("cycle-en", "위 화면", "화면 탭에서 Y를 눌러 재생 중에 돌려 볼 화면을 고르세요. 이 예에서는 표지와 분석만 켰습니다."),
    ("all-on", "전체 선택", "위 화면 목록에서 X를 누르면 네 화면을 모두 켭니다. B로 나가면 선택이 유지됩니다."),
    ("input-en", "언어", "START를 누르고 X를 두 번 누르면 조작 탭입니다. 첫 줄에서 한국어와 English를 바꿀 수 있습니다."),
    ("buttons-en", "버튼", "재생 화면에서 쓸 버튼을 고릅니다. L +와 R +는 0.5초 이상 누르는 동작입니다."),
    ("actions-en", "동작", "선택한 버튼에 연결할 동작을 누르세요. X로 해당 버튼만 원래대로 복원합니다."),
    ("locked-en", "덮개", "덮개 잠금을 켜면 닫았을 때 L과 R을 포함한 모든 조작이 잠깁니다."),
    ("device-en", "절전", "절전은 화면 갱신과 표지 미리 읽기를 줄입니다. 화면 끄기에서 두 화면이 꺼질 시간을 정할 수 있습니다."),
    ("saver-clock", "시계", "시계가 위 화면에 나타나면 아래 화면은 꺼집니다. X를 누르면 보호기를 끕니다. 가상 DSi의 기본 시각으로 촬영했습니다."),
    ("saver-track", "곡 정보", "현재 재생 중인 곡과 경과 시간을 표시합니다. 화면을 누르면 원래 화면이 열립니다."),
    ("menu", "메뉴", "재생 화면에서 오른쪽 위 메뉴를 누르세요. X를 다른 기능에 지정해도 쓸 수 있습니다."),
)
DESIGNS = {
    "ipod": "MENU → 음악 → 모든 곡에서 휠을 돌려 고르고 가운데를 눌러 재생합니다. 재생 중에는 휠로 음량과 재생 위치를 조절합니다.",
    "itunes": "은색 재생 단추와 연녹색 액정입니다. PC의 실용형 보기에서 앨범 표지를 넘겨 보세요.",
    "classicamp": "금빛 번개와 초록색 분석기, 각진 금속 키를 조합한 90년대 PC 플레이어입니다.",
    "luna": "파란 하늘과 초록 언덕, 둥근 초록 재생 단추가 있는 2000년대 바탕화면입니다.",
    "diner": "불이 켜진 주크박스와 체크무늬 바닥, 빨간 크롬 단추를 담았습니다.",
    "folder": "은빛 폴더폰을 열면 보랏빛 밤하늘이 펼쳐집니다. 안테나가 한 칸씩 차오르고 작은 별이 반짝입니다.",
    "soda": "여름 해변의 작은 라디오를 민트색 창과 주황색 다이얼로 꾸몄습니다. 거품이 떠오르듯 점들이 반짝입니다.",
    "orbit": "검은 유리 위 레코드 둘레를 붉은빛이 돕니다. 금속 키와 짧은 전자음을 맞췄습니다.",
    "stride": "선명한 적색과 청록색을 큼직하게 나눴습니다. 작은 색 블록이 차례로 솟고 현을 튕긴 듯한 짧은 소리가 납니다.",
    "ion": "짙은 청색 위에 파형과 동심원을 그렸습니다. 전자음 끝에 얇은 금속성 배음이 남습니다.",
    "pop": "둥근 헤드폰과 사탕색 버튼, 튀어 오르는 점에 탄력 있는 전자음을 맞췄습니다.",
    "studio": "나뭇결과 금속 스위치, 주황색 조명을 조합했습니다. 위의 두 줄은 실제 좌우 음량에 반응합니다.",
    "prism": "반투명한 파스텔 색면 위로 종이비행기가 지나갑니다. 효과음도 가볍게 번집니다.",
    "lagoon": "투명한 재생 버튼에 여름 바다와 무지갯빛 CD를 담았습니다.",
    "matrix": "연두색 액정과 한 칸씩 차오르는 눈금, 은색 조그 다이얼을 조합했습니다.",
    "berry": "분홍색 폴더폰에 달던 하트 장식과 작은 별, 체크무늬를 그렸습니다.",
    "arcade": "픽셀 로봇이 헤드폰을 썼습니다. 조작부는 파란 키캡과 노란 버튼입니다.",
    "metro": "야간 라디오의 호박색 조명과 해 질 무렵의 도심을 담았습니다.",
    "crystal": "푸른 유리와 음표가 있는 첫 실행 기본 화면입니다.",
    "matte": "무광 검정 바탕과 주황색 조작부로 대비를 높였습니다.",
    "pulse": "남색 바탕의 레코드와 민트색 빛이 재생 위치를 강조합니다.",
    "tape": "크림색 카세트테이프와 주황색 줄무늬를 조합했습니다.",
}
DESIGNS_EN = {
    "ipod": "Choose MENU → Music → All tracks. Spin the wheel and press the center to play. During playback, tap the center to switch between volume and seeking.",
    "itunes": "Brushed silver and a pale green display. Flip through albums in the PC library view.",
    "classicamp": "A gold bolt, green analyzer and square metal keys from the desktop MP3 era.",
    "luna": "Blue sky, rolling hills and a glossy green play button.",
    "diner": "A neon jukebox, checkerboard floor and cherry-red chrome keys.",
    "folder": "A silver flip phone opens under a lilac night sky. A signal meter fills bar by bar and tiny stars twinkle.",
    "soda": "A beach radio with a mint display and a warm orange dial. Small bubbles catch the light as they rise.",
    "orbit": "Ruby lights circle a record behind dark glass. A short electronic tone accompanies the metal keys.",
    "stride": "A vermilion record and teal keys. Small blocks rise in sequence to a short plucked note.",
    "ion": "Fine blue lines pulse around a waveform. The electronic tone ends with a metallic overtone.",
    "pop": "Rounded headphones, candy colors and bouncing dots go with an elastic pitch drop.",
    "studio": "Wood grain, metal switches and warm meters. The two rows above respond to the left and right audio channels.",
    "prism": "A tiny paper plane glides across translucent pastel shapes as two close pitches ring together.",
    "lagoon": "A summer sea and an iridescent CD behind clear playback controls.",
    "matrix": "An LCD in pale green, stepped meters and a silver jog dial.",
    "berry": "A pink flip phone with a heart charm, small stars and a checked background.",
    "arcade": "A pixel robot wears headphones. Blue keycaps surround a yellow button.",
    "metro": "Amber dial lighting and a twilight skyline on a portable radio.",
    "crystal": "Blue glass and a music note. This is the default theme on first launch.",
    "matte": "A low-glare black panel with high-contrast orange controls.",
    "pulse": "Mint light marks your position on a midnight blue record player.",
    "tape": "A cream cassette player with orange stripes and a pair of turning reels.",
}
GUIDE_EN = {
    "sound-en": ("Sound", "The default Idle setting is silent during music. Select Soft or On for sounds while listening."),
    "display-en": ("Display", "Choose a theme and brightness on the Display tab. Tap Test to preview the saver."),
    "cycle-en": ("View cycle", "Press Y on the Display tab to choose which screens to cycle through during playback. Only Art and Scope are on here."),
    "all-on": ("All views", "Press X in the list to turn all four views on. Press B to go back and keep your choices."),
    "input-en": ("Language", "Press START and then X twice. Choose English or 한국어 in the first row."),
    "buttons-en": ("Buttons", "Pick a button to remap on the player. L + and R + mean a hold of at least half a second."),
    "actions-en": ("Actions", "Choose an action. X restores the default for the selected button."),
    "locked-en": ("Lid lock", "With Lid lock enabled, closing the lid disables every control, including L and R."),
    "device-en": ("Power", "Power save reduces redraws and cover preloading. Screen off sets the delay for both screens."),
    "saver-clock": ("Clock", "The clock stays on the top screen. The lower screen turns off. Press X to turn the saver off. The date here is the emulator default."),
    "saver-track": ("Track", "See the artist, track and elapsed time. Tap to return to the previous screen."),
    "menu": ("Menu", "Tap Menu on the touchscreen even if you have remapped the X button."),
}
# v0.47, same core and stimulus, 65 visible 24/96 EQ windows per device.
# Sum of draw_permille from the two Play-0001.csv files. See Validation.md.
REFERENCE = {"sd": 13594, "slot": 11300}
CORE = "068ef39083b4983819ee4ee25c748ff4be59f049"


def png(path):
    buf = path.read_bytes()
    error = f"Expected a valid native two-screen capture: {path}"
    if (len(buf) < 45 or not buf.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR") or
            struct.unpack_from(">II", buf, 16) != (256, 384)):
        raise SystemExit(error)
    # Reject incomplete copies, even if the PNG header made it to disk.
    pos, pixels = 8, False
    while pos + 12 <= len(buf):
        end = pos + 8 + struct.unpack_from(">I", buf, pos)[0]
        if (end + 4 > len(buf) or zlib.crc32(buf[pos+4:end]) != struct.unpack_from(">I", buf, end)[0]):
            raise SystemExit(error)
        kind = buf[pos+4:pos+8]
        if kind == b"IEND":
            if not pixels or end != pos + 8 or end + 4 != len(buf):
                raise SystemExit(error)
            break
        pixels |= kind == b"IDAT"
        pos = end + 4
    else:
        raise SystemExit(error)
    return "data:image/png;base64," + base64.b64encode(buf).decode("ascii")


def sound(path):
    raw = path.read_bytes()
    try:
        with wave.open(io.BytesIO(raw), "rb") as wav:
            frames = wav.getnframes()
            if (wav.getnchannels() != 1 or wav.getframerate() != 48000 or wav.getsampwidth() != 2 or
                    not 480 < frames < 8000 or len(wav.readframes(frames)) != 2*frames):
                raise ValueError
    except (wave.Error, ValueError, EOFError) as exc:
        raise SystemExit(f"Bad music player recording: {path}") from exc
    return "data:audio/wav;base64," + base64.b64encode(raw).decode("ascii")


def measurements(emu, mode, version):
    def load(test):
        path = emu / f"{test}-{mode}" / "Play-0001.csv"
        rows = parse(path.read_bytes())
        expected = "sd" if mode == "sd" else "fat"
        if any(r["version"] != version or r["build"] != "unified" or r["source"] != expected or
               any(r[c] for c in COUNTERS) for r in rows):
            raise ValueError(f"Unexpected build, card or playback errors in {path}")
        return rows

    try:
        rows = load("stress")
        states = display_windows(load("display"))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Cannot read {mode} measurements: {exc}") from exc
    fields = dict(state=1, visible=1, economy=0, top_view=3, eq=1, bits=24, rate_hz=96000, codec="flac")
    values = [r["draw_permille"] for r in rows if all(r[k] == v for k, v in fields.items())]
    if len(values) < 60 or any(not 0 <= n <= 1000 for n in values):
        raise SystemExit(f"Incomplete spectrum series: {mode}")
    return dict(history=[REFERENCE[mode] / 650, sum(values) / (len(values) * 10)],
                samples=len(values), display=[sum(r["draw_permille"] for r in group) / (len(group) * 10)
                                             for group in states],
                counts=[len(group) for group in states])


def desktop_views(outputs, installed):
    folder = outputs / "desktop-captures"
    if not (folder / "captures.json").exists():
        return {}
    data = json.loads((folder / "captures.json").read_text("ascii"))
    if data["player"] != hashlib.sha256((outputs / "player-files.sha256").read_bytes()).hexdigest():
        raise SystemExit("Refresh PC captures with workspace.py test-desktop")
    shots = {}
    for key in installed:
        for suffix in ("", "-en"):
            # Show a working player when a localized music-page capture is available.
            view = {"ipod":"ipod-songs", "classicamp":"classicamp-player", "diner":"diner-player",
                    "luna":"luna-player", "itunes":"itunes-flow", "itunes-en":"itunes-flow-en"}.get(key+suffix)
            name = (view or key+suffix) + ".png"
            images = data["views" if view else "files"]
            buf = (folder / name).read_bytes()
            if (images.get(name) != hashlib.sha256(buf).hexdigest()
                    or buf[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack_from(">II", buf, 16) != (1060, 660)):
                raise SystemExit(f"Invalid Windows capture: {name}")
            shots[key+suffix] = "data:image/png;base64," + base64.b64encode(buf).decode("ascii")
    return shots


def render_gallery(outputs, version, digests):
    emu = outputs / "emulator"
    summary = (emu / "summary.txt").read_text(encoding="utf8").splitlines()
    rom = digests["dsi_music.nds"]
    manifest = emu / "player-files.sha256"
    if (not manifest.exists() or manifest.read_bytes() != (outputs / manifest.name).read_bytes() or
            not summary or summary[0] != f"spu on {CORE}" or f"ROM SHA256 {rom}" not in summary or
            any(not any(line.startswith(f"{mode} {test} PASS:") for line in summary)
                for mode in REFERENCE for test in ("themes", "stress", "display", "preferences", "chimes"))):
        raise SystemExit("Run workspace.py emulate on the current standard ROM first")
    if not any(line.startswith("sd english PASS:") for line in summary):
        raise SystemExit("Run workspace.py emulate to capture English screens first")
    if not any(line.startswith("sd preferences-ko PASS:") for line in summary):
        raise SystemExit("Run workspace.py emulate to capture Korean controls first")
    folder = emu / "themes-sd"
    english = emu / "english-sd"
    installed = [src.split("/")[1] for src in digests if src.endswith("/theme.ini")]
    order = [i for i in DESIGNS if i in installed] + sorted(set(installed) - DESIGNS.keys())
    desktop = desktop_views(outputs, installed)
    themes = []
    for key in order:
        ini = (outputs / "themes" / key / "theme.ini").read_text(encoding="utf8")
        attrs = dict(line.split("=", 1) for line in ini.splitlines() if "=" in line)
        colors = [attrs["hilite"], attrs["bg"]]
        if not all(re.fullmatch(r"[0-9a-fA-F]{6}", c) for c in colors):
            raise SystemExit(f"Invalid swatch in {key}")
        def screens(directory):
            frames = [png(directory / (key + ("-" + suffix if suffix else "") + ".png"))
                      for suffix, _ in VIEWS]
            motion = [png(directory / f"{key}-motion{i}.png") for i in range(1, 7)]
            return dict(frames=frames, motion=motion, desktop=desktop.get(key + ('-en' if directory == english else '')))

        clips = [sound(emu / "chimes-sd" / f"{key}-{k}.wav") for k, _ in EFFECTS]
        themes.append(dict(name=attrs["name"], colors=colors, clips=clips, key=key,
                           note=DESIGNS.get(key, ""), **screens(folder),
                           en=dict(note=DESIGNS_EN.get(key, ""), **screens(english))))
    series = [measurements(emu, mode, version) for mode in REFERENCE]
    guide = []
    for name, label, note in GUIDE:
        ko = png(emu / "preferences-ko-sd" / (name.replace("-en", "-ko") + ".png"))
        en = png(emu / "preferences-sd" / f"{name}.png")
        en_label, en_note = GUIDE_EN[name]
        guide.append(dict(label=label, note=note, shot=ko,
                          en=dict(label=en_label, note=en_note, shot=en)))
    pages = ["grid.png"] + [f"grid{i+1}.png" for i in range(1, (len(themes)+8)//9)]
    data = dict(themes=themes, grids=[png(folder / name) for name in pages],
                englishGrid=[png(english / name) for name in pages],
                guide=guide, events=[label for _, label in EFFECTS], version=version, rom=rom[:12],
                views=[label for _, label in VIEWS], series=series)
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", r"\u003c")
    template = Path(__file__).with_name("theme_gallery.html").read_text(encoding="utf8")
    html = template.replace("/*GALLERY_DATA*/", payload)
    dest = outputs / "Theme-Gallery.html"
    dest.write_bytes(html.encode("utf8"))
    print(f"{dest.name}: {len(themes)} themes x {len(VIEWS)} views x 2 languages + motion, sounds and controls, "
          f"ROM {rom[:12]}, gallery SHA256 {hashlib.sha256(dest.read_bytes()).hexdigest()}")
