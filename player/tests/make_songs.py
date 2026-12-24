"""A folder with archives of one and of three songs. usage: make_songs.py FOLDER MEDIA"""
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "formats"))
from test_sdat import DC, note, params, sbnk, sdat, simple, sseq, swar, wait  # noqa: E402

out, media = map(Path, sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
tune = [note(60 + i % 12, 100, 40) for i in range(24)]
play = [x for n in tune for x in (n, wait(48))]
bank = sbnk([(1, params())])
(out / "2 game.sdat").write_bytes(sdat([(sseq(play[k:]), 0, 127, 64, 0) for k in (0, 2, 4)], [(bank, [0])], [swar([DC])],
                                       names=["SEQ_ONE", "SEQ_TWO", "SEQ_THREE"]))
(out / "3 single.sdat").write_bytes(simple(play))
shutil.copy(media / "m128_44k.mp3", out / "1 first.mp3")
shutil.copy(media / "f16_44k.flac", out / "4 last.flac")
shutil.copy(media / "f16_44k.flac", out / "wrong.wav")
