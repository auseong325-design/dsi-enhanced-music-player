# Sounds of the toys: recordings cut at the contacts, plus bodies and tones made from numbers. Each
# exists in three states: the clean cut, one trip through the codecs of about 2005, and several.
# Only recordings under CC0 or CC BY 4.0 (tools/toys/SOURCES.md) go in.
import concurrent.futures as cf, json, os, struct, subprocess, wave
import numpy as np
from scipy import signal
from art import HERE, project
from audio import read, env, onsets, measure

RATE = 44100
SRC = os.environ.get('TOY_SOURCES') or project() + '/.local/toys-070/touch/sources'
F = SRC + '/fsd/'

def cut(p, t0, t1, a=.0008, b=.004):                # seconds t0..t1 of a file, with short fades
    x, r = read(p); x = x if r == RATE else signal.resample_poly(x, RATE, r); s = x[int(t0 * RATE):int(t1 * RATE)].copy(); n, m = max(1, int(a * RATE)), max(1, int(b * RATE)); s[:n] *= np.linspace(0, 1, n); s[-m:] *= np.linspace(1, 0, m) ** 2; return s
def pitch(x, k): return signal.resample(x, max(8, int(len(x) / k)))
def eq(x, *bands):                                  # (hz, dB, Q)
    for f, g, q in bands:
        A = 10 ** (g / 40); w = 2 * np.pi * f / RATE; al = np.sin(w) / (2 * q); c = np.cos(w)
        x = signal.lfilter([1 + al * A, -2 * c, 1 - al * A], [1 + al / A, -2 * c, 1 - al / A], x)
    return x
def lp(x, f, n=2): return signal.sosfilt(signal.butter(n, f, 'lp', fs=RATE, output='sos'), x)
def hp(x, f, n=2): return signal.sosfilt(signal.butter(n, f, 'hp', fs=RATE, output='sos'), x)
def bp(x, a, b, n=2): return signal.sosfilt(signal.butter(n, (a, b), 'bp', fs=RATE, output='sos'), x)
def decay(x, ms, at=0): t = np.maximum(0, np.arange(len(x)) / RATE - at); return x * 10 ** (-t / (ms / 1000))
def unit(x): return x / (np.abs(x).max() + 1e-9)
def mix(*a):                                        # (sound, level, seconds later) ...
    n = max(int(t * RATE) + len(x) for x, g, t in a); o = np.zeros(n)
    for x, g, t in a: i = int(t * RATE); o[i:i + len(x)] += unit(x) * g
    return o
def modes(ms, *m):                                  # a struck body: (hz, level, ms to -20 dB)
    t = np.arange(int(ms / 1000 * RATE)) / RATE; return sum(g * np.sin(2 * np.pi * f * t + .3) * 10 ** (-t / (d / 1000)) for f, g, d in m)
def noise(ms, seed=70): return np.random.default_rng(seed).standard_normal(int(ms / 1000 * RATE))
def around(x, ms):                                  # makes a loop: its end runs into its beginning
    n = int(ms / 1000 * RATE); y = x.copy(); y[:n] = x[:n] * np.linspace(0, 1, n) + x[-n:] * np.linspace(1, 0, n); return y[:-n]
def fm(f, ms, idx, ratio, d): t = np.arange(int(ms / 1000 * RATE)) / RATE; e = 10 ** (-t / (d / 1000)); return np.sin(2 * np.pi * f * t + idx * e * np.sin(2 * np.pi * f * ratio * t)) * e * np.minimum(1, t * 700)
def part(x, t0, t1, b=.003): s = x[max(0, int((t0 - .0012) * RATE)):int(t1 * RATE)].copy(); s[:30] *= np.linspace(0, 1, 30); m = min(int(b * RATE), len(s) // 2); s[-m:] *= np.linspace(1, 0, m) ** 2; return s
def peak_after(x, t0, t1): a, b = int(t0 * RATE), int(t1 * RATE); return (a + env(x, RATE, 1)[a:b].argmax()) / RATE

def punch(x, y, ms, floor, dry, top):               # the codec smears a click: its colour stays, the moment of the hit comes back
    ex, ey = env(x, RATE, ms), env(y, RATE, ms); k = np.clip(np.maximum(ex, ex.max() * 10 ** (floor / 20) * (ex > ex.max() * 1e-4)) / (ey + ex.max() * 1e-3), 0, 5)
    return y * k * (1 - dry) + lp(x, top, 4) * dry

STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
IDX = (-1, -1, -1, -1, 2, 4, 6, 8)
def adpcm(x):                                       # the 4-bit format of the sound circuit, first index chosen by trial
    q = np.clip(np.round(x * 32767), -32767, 32767).astype(int).tolist(); q += [0] * (-len(q) % 8); best = None
    for i0 in range(0, 89, 11):
        p, i, out, err = q[0], i0, [], 0
        for k, v in enumerate(q):
            st = STEP[i]; d = v - p; c = 8 if d < 0 else 0; c |= min(7, abs(d) * 4 // st); g = st >> 3
            if c & 1: g += st >> 2
            if c & 2: g += st >> 1
            if c & 4: g += st
            p = max(-32767, min(32767, p - g if c & 8 else p + g)); i = max(0, min(88, i + IDX[c & 7])); out.append(c); err += (p - v) ** 2
            if best and err > best[0]: break
        else:
            if best is None or err < best[0]: best = (err, i0, out)
    o = best[2]; return struct.pack('<hH', q[0], best[1]) + bytes(o[k] | o[k + 1] << 4 for k in range(0, len(o), 2)), best[0], sum(v * v for v in q)

class Bank:
    """group(name, volume 0..127, take, take ...): S_name in the program. loop=True: one take that goes round.
    Then bake()."""
    TIMER = (352, 352, 704)                         # 47.6 kHz or half of it: the circuit does not smooth, other rates whistle
    def __init__(s, ident): s.ident, s.groups, s.clips = ident, [], []; s.work = (os.environ.get('TOY_WORK') or project() + '/.local/box-062/work/toys') + '/' + ident; os.makedirs(s.work, exist_ok=True)
    def group(s, name, vol, *takes, loop=False):
        assert name not in [g[0] for g in s.groups], name; s.groups.append((name, len(s.clips), len(takes), loop)); [s.clips.append((name, unit(np.asarray(t, float)) * .97, vol)) for t in takes]
    def wear(s, x, chain):
        # The whole bank in one file with silences, through real encoders (ffmpeg in WSL), found again by its delay.
        w = wave.open(s.work + '/w.wav', 'wb'); w.setparams((1, 2, RATE, 0, 'NONE', '')); w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes()); w.close()
        here = s.work.replace('\\', '/'); here = '/mnt/' + here[0].lower() + here[2:] if here[1:2] == ':' else here
        open(s.work + '/w.sh', 'w', newline='\n').write(f'cd "{here}" || exit 1\ncp w.wav w0.wav\n' + ''.join(f'ffmpeg -v error -y -i w0.wav {c} && ffmpeg -v error -y -i {c.split()[-1]} -ac 1 -ar 44100 -c:a pcm_s16le w1.wav && mv w1.wav w0.wav || exit 1\n' for c in chain))
        run = ['wsl.exe', '-d', 'Ubuntu', '--', 'bash', here + '/w.sh'] if os.name == 'nt' else ['bash', here + '/w.sh']
        subprocess.run(run, check=True, env={**os.environ, 'MSYS_NO_PATHCONV': '1'}, stdin=subprocess.DEVNULL)
        y, _ = read(s.work + '/w0.wav'); n = 1 << 19; c = np.fft.irfft(np.fft.rfft(y[:n], 2 * n) * np.conj(np.fft.rfft(x[:n], 2 * n))); d = int(c[:20000].argmax()); y = y[d:]; return np.concatenate([y, np.zeros(max(0, len(x) - len(y)))])[:len(x)]
    def bake(s):
        gap = np.zeros(int(.08 * RATE)); line = [gap]; pos = []; n = len(gap)
        for name, x, v in s.clips: pos.append((n, len(x))); line += [x * .8, gap]; n += len(x) + len(gap)
        line = np.concatenate(line)
        mid = s.wear(line, ['-ar 22050 -c:a wmav1 -b:a 48k a.wma', '-ar 22050 -c:a adpcm_ima_wav b.wav'])
        old = s.wear(line, ['-ar 11025 -c:a nellymoser -b:a 22k a.flv', '-ar 22050 -c:a wmav1 -b:a 24k b.wma', '-ar 11025 -c:a adpcm_ima_wav c.wav', '-ar 11025 -c:a nellymoser -b:a 22k d.flv'])
        jobs = []
        for w, src in enumerate((line, mid, old)):
            rate = 33513982 / 2 / s.TIMER[w]
            for (a, m), (name, _, v) in zip(pos, s.clips):
                x = src[a:a + m]; x = x if w == 0 or m > .3 * RATE else punch(line[a:a + m], x, *((1.2, -40, .25, 8500) if w == 1 else (3.0, -30, .12, 4200))); y = signal.resample(np.concatenate([x, np.zeros(512)]), int((m + 512) * rate / RATE))[:int(m * rate / RATE)]
                if w == 2: y = np.round(y * 110) / 110       # and saved with eight bits at the end
                jobs.append((unit(y) * .97, s.TIMER[w], v))
        with cf.ProcessPoolExecutor(5) as ex: s.enc = list(ex.map(adpcm, [j[0] for j in jobs]))
        s.jobs = jobs; np.save(s.work + '/line.npy', np.stack([line, mid, old]).astype(np.float32)); json.dump(pos, open(s.work + '/pos.json', 'w'))
        q = len(s.clips)
        for w in range(3): e = sum(x[1] for x in s.enc[w * q:(w + 1) * q]); p = sum(x[2] for x in s.enc[w * q:(w + 1) * q]); print(f'    state {w}: 4-bit SNR {10 * np.log10(p / max(1, e)):.1f} dB', end='')
        print(); return s
    def packed(s):
        q = len(s.clips); loops = [g[3] for g in s.groups for _ in range(g[2])]; clips = b''; out = []
        for w in range(3):
            b = bytearray()
            for i in range(q): data = s.enc[w * q + i][0]; _, timer, v = s.jobs[w * q + i]; clips += struct.pack('<IIHBB', len(b), len(data), timer, v, int(loops[i])); b += data
            out.append(bytes(b))
        return clips, b''.join(struct.pack('<HBB', g[1], g[2], 0) for g in s.groups), out
