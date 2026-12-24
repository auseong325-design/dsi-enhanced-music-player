# Shared audio tools: reading, onsets, simple measures.
import numpy as np, wave
from scipy import signal
def read(p):
    w = wave.open(p, 'rb'); n = w.getnframes(); c = w.getnchannels(); b = w.getsampwidth(); r = w.getframerate(); d = w.readframes(n)
    a = np.frombuffer(d, '<i2').astype(float) / 32768 if b == 2 else np.frombuffer(b''.join(b'\0' + d[i:i + 3] for i in range(0, len(d), 3)), '<i4').astype(float) / 2 ** 31
    return a.reshape(-1, c).mean(1), r
def env(x, r, ms=1.0):
    n = max(1, int(r * ms / 1000)); return np.sqrt(np.convolve(x * x, np.ones(n) / n, 'same'))
def onsets(x, r, floor=-38, gap=.03, rise=2.2):
    # Times where the high band jumps out of what was there just before.
    y = signal.sosfilt(signal.butter(2, 500, 'hp', fs=r, output='sos'), x); e = env(y, r, .7); h = max(1, int(r * .0005)); e = e[::h]; k = int(.008 / .0005)
    past = np.array([e[max(0, i - k):max(1, i - 2)].mean() for i in range(len(e))]); pk = e.max(); out = []; last = -1
    for i in range(1, len(e)):
        t = i * h / r
        if e[i] > pk * 10 ** (floor / 20) and e[i] > rise * past[i] and t - last > gap: out.append(t); last = t
    return out
def measure(x, r):
    e = env(x, r, 1.5); i = e.argmax(); p = e[i]; below = np.nonzero(e[i:] < p / 10)[0]; dec = below[0] / r * 1000 if len(below) else -1
    seg = x[max(0, i - int(.002 * r)):i + int(.04 * r)]; seg = seg * np.hanning(2 * len(seg))[len(seg):]; S = np.abs(np.fft.rfft(seg, 8192)) ** 2; f = np.fft.rfftfreq(8192, 1 / r); S[f < 80] = 0
    return dict(pk=20 * np.log10(p + 1e-9), dec=dec, cen=(S * f).sum() / S.sum(), top=f[S.argmax()], hi=S[f > 5000].sum() / S.sum())
