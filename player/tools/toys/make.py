# Makes toys: python -X utf8 make.py tape cd ... | box | all        (Windows, numpy, scipy, Pillow; ffmpeg in WSL)
# A toy ID is a file ID.py here with
#   build() -> Set           the pieces, pictures and numbers
#   sounds(bank)             bank.group(...) for every S_ name
#   mini() -> Mesh, [Tex]    the small one in the drawer, in its real size, front to +z, long side along x
#   FORM = dict(...)         how it lies in the drawer: see box.py
import importlib, os, sys
import art, mold, sound

ALL = ['tape', 'phone', 'globe', 'keys', 'floppy', 'cd', 'capsule', 'camera', 'rings', 'spring', 'pinwheel', 'musicbox']     # as the TOY_ numbers of toy.h
EXTRA = ['lie']                                     # a second one for a place that is taken: small in the drawer too, after the others
def make(ident):
    m = importlib.import_module(ident); b = sound.Bank(ident); m.sounds(b); mold.write(ident, m.build(), b.bake(), getattr(m, 'LIMIT', None))
if __name__ == '__main__':
    want = sys.argv[1:] or ['all']
    if want == ['all']: want = [t for t in ALL + EXTRA if os.path.exists(f'{art.HERE}/{t}.py')] + ['box']
    for t in want: make(t)
