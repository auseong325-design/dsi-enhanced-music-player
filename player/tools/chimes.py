"""Compile original, short mono UI sounds to the DS SPU's 4-bit ADPCM format.

Fixed sequences and bounded envelopes. No audio input, DSP library, random
state or file reads on a UI event. The gallery uses real emulator captures.
"""

from bisect import bisect_left
from functools import lru_cache
import math
from pathlib import Path
import struct
import sys

RATE = 33513982 / (2 * 704)
EVENTS = ("move", "open", "back", "apply")
# Fundamental, colour, interval for the answering note, duration scale.
VOICES = {
    "ipod": (783.99, "key", 1.5, .32),
    "classicamp": (311.13, "bit", 1.5, .37),
    "itunes": (932.33, "ping", 1.2599, .44),
    "luna": (554.37, "bell", 1.4983, .50),
    "diner": (392., "coin", 1.3333, .43),
    "crystal": (1046.5, "glass", 1.50, 1.06),
    "matte": (369.99, "key", 1.25, .78),
    "pulse": (493.88, "sweep", 1.50, .89),
    "tape": (277.18, "latch", 1.20, .76),
    "lagoon": (783.99, "bubble", 1.50, 1.03),
    "matrix": (1318.51, "beep", 1.33333, .73),
    "berry": (1174.66, "charm", 1.26, 1.08),
    "arcade": (659.26, "square", 1.50, .96),
    "metro": (440., "radio", 1.33333, .84),
    "stride": (698.46, "pluck", 1.26, .93),
    "ion": (587.33, "orbit", 1.50, 1.04),
    "pop": (523.25, "rubber", 1.33333, .91),
    "studio": (329.63, "switch", 1.20, .82),
    "prism": (880., "air", 1.50, 1.10),
    "folder": (739.99, "poly", 1.4983, 1.02),
    "soda": (987.77, "droplet", 1.3348, .93),
    "orbit": (415.30, "touch", 1.1892, .81),
}
STEP = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
    41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
    190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
    724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767,
)
INDEX = (-1, -1, -1, -1, 2, 4, 6, 8)


def tone(timbre, hz, t, u):
    p = math.tau * hz * t
    s = math.sin
    # Analytic phase for sweeps. For switches use damped, slightly
    # inharmonic resonators to avoid a burst of full-band noise.
    if timbre == "bit":
        return (s(p)+.24*s(3*p)+.16*s(5*p))*math.exp(-3*u)
    if timbre == "ping":
        return (s(p)+.28*s(2.01*p)+.12*s(3.27*p))*math.exp(-3.6*u)
    if timbre == "bell":
        return (s(p)+.44*s(1.5*p)+.26*s(2.003*p))*math.exp(-1.25*u)
    if timbre == "coin":
        return s(p)*math.exp(-2*u)+(.63*s(3.11*p)+.31*s(5.19*p))*math.exp(-6*u)
    if timbre == "glass":
        return s(p) + .33*s(p*2.015)*math.exp(-4*u) + .18*s(p*2.71)
    if timbre == "key":
        return (s(p) + .48*s(p*2.37) + .29*s(p*4.4))*math.exp(-5*u)
    if timbre == "sweep":
        return s(p*(1.27-.23*u) + .45*s(2.004*p))
    if timbre == "latch":
        return (s(p*1.04) + s(p*4.93) + .7*s(p*6.13))*math.exp(-10*u) + .25*s(p)*math.exp(-4*u)
    if timbre == "bubble":
        return s(p*(.72+.45*u)+.13*s(2*p)) * (1-.6*u)
    if timbre == "beep":
        return (s(p)+.13*s(2*p)) * min(1, 6*(1-u))
    if timbre == "charm":
        return s(p) + .41*s(p*1.502) + .15*s(p*2.5) + .13*s(p*3.21)*math.exp(-5*u)
    if timbre == "square":
        return s(p) + s(3*p)/3 + s(5*p)/5 + s(7*p)/7
    if timbre == "radio":
        return (s(p+.6*s(3*p)*math.exp(-6*u)) + .34*s(p*3.97))*math.exp(-u)
    if timbre == "pluck":
        return s(p) + .6*s(2*p)*math.exp(-6*u) + .21*s(3*p)*math.exp(-7*u)
    if timbre == "orbit":
        return (s(p+.73*s(p*1.501)*math.exp(-3*u)) + .33*s(p*2.008)) * (1-.34*s(3*math.pi*u))
    if timbre == "rubber":
        return s(p*(1.62-.55*u)) + .24*s(p*(3.24-1.1*u))
    if timbre == "switch":
        return s(p*(1.13-.16*u))*math.exp(-3*u) + (.7*s(p*5.4)+.6*s(p*7.3))*math.exp(-9*u)
    if timbre == "air":
        return (s(p) + .47*s(p*1.003) + .33*s(1.998*p)+.17*s(p*2.41))*math.sin(math.pi*u)**.6
    if timbre == "poly":
        # Two FM operators and a faint fifth, like a tiny polyphonic ringer.
        return s(p + 1.1*s(2*p)*math.exp(-5*u)) + .29*s(1.5*p) + .12*s(3.012*p)
    if timbre == "droplet":
        return s(p*(.81+.38*u)) + .4*s(2.0*p*(.81+.38*u))*math.exp(-4*u)
    if timbre == "touch":
        return s(p) * math.exp(-1.9*u) + .33*s(3.12*p)*math.exp(-7*u) + .24*s(5.21*p)*math.exp(-10*u)
    raise ValueError(timbre)


def synth(theme, event):
    hz, timbre, ratio, scale = VOICES[theme]
    duration = {"move":.038, "open":.085, "back":.065, "apply":.120}[event]*scale
    n = round(duration*RATE/8)*8
    # Offsets and durations as fractions of the available time.
    notes = {
        "move": [(0, 1, 1, .78)],
        "open": [(0, .64, 1, .78), (.33, .67, ratio, 1)],
        "back": [(0, .62, 1, .77), (.30, .70, 1/ratio, .88)],
        "apply": [(0, .49, 1, .7), (.25, .50, 1.26, .74), (.52, .48, ratio, 1)],
    }[event]
    if timbre in ("latch","switch"):
        notes.append((.28, .68, .74, .45))
    samples = [0.] * n
    for start, length, pitch, level in notes:
        begin, end = round(start*n), min(n-1, round((start+length)*n))
        for i in range(begin,end):
            t = (i-begin)/RATE
            u = (i-begin)/(end-begin)
            attack = math.sin(min(1, t/.0022)*math.pi/2)**2
            release = math.sin(min(1, (end-i)/(RATE*.008))*math.pi/2)**2
            decay = .85 if timbre in ("air", "beep", "square") else 2.3
            window = attack*release*math.exp(-u*decay)
            samples[i] += level*window*tone(timbre,hz*pitch,t,u)
    peak = max(map(abs,samples))
    rms = math.sqrt(sum(x*x for x in samples)/len(samples))
    volume = min(25000/peak, (4100 if event=="move" else 5600)/rms)
    return [round(x*volume) for x in samples]


def update(predictor, index, code):
    step = STEP[index]
    diff = (step >> 3) + sum((step >> (2-i)) for i in range(3) if code & (1 << i))
    v = predictor - diff if code & 8 else predictor + diff
    return max(-32767, min(32767, v)), max(0, min(88, index+INDEX[code & 7]))


# Sorted by signed delta so we can examine nearby codes in both directions.
# The encoder is a build tool. The console still plays 4 bits per sample,
# without a software decoder or an extra copy on the real-time path.
CODES = tuple(range(15, 7, -1)) + tuple(range(8))
DELTAS = tuple(tuple((-1 if code & 8 else 1) * (
    (step >> 3) + sum(step >> (2-bit) for bit in range(3) if code & (1 << bit))
) for code in CODES) for step in STEP)
NEXT = tuple(tuple(min(88, max(0, index + INDEX[code & 7])) for code in CODES)
             for index in range(len(STEP)))


def encode(samples):
    # A greedy step can leave the next attack far outside the predictor's
    # range. Keep 32 possible paths through the clip and choose the one with
    # the smallest accumulated squared error. Merge identical decoder states.
    assert samples[0] == 0 and len(samples) % 8 == 0
    paths = [(0, 0, 0)]  # error, predictor, step index after the silent nibble
    history = []
    for target in samples[1:]:
        candidates = []
        for parent, (cost, pred, index) in enumerate(paths):
            choices = DELTAS[index]
            k = bisect_left(choices, target - pred)
            for j in range(max(0, k-3), min(16, k+3)):
                value = pred + choices[j]
                if -29000 <= value <= 29000:
                    candidates.append((cost + (value-target)**2, value, NEXT[index][j],
                                       parent, CODES[j]))
        paths, links, seen = [], [], set()
        for cost, value, index, parent, code in sorted(candidates):
            if (value, index) in seen:
                continue
            seen.add((value, index))
            paths.append((cost, value, index))
            links.append((parent << 4) | code)
            if len(paths) == 32:
                break
        if not paths:
            raise ValueError("Cue exceeds the ADPCM peak budget")
        history.append(links)
    # Header = zero predictor, index zero. Nibble zero decodes to silence.
    data = bytearray(4 + len(samples)//2)
    parent = 0
    for i in range(len(samples)-1, 0, -1):
        link = history[i-1][parent]
        data[4 + i//2] |= (link & 15) << (4 if i & 1 else 0)
        parent = link >> 4
    return bytes(data)


def decode(data):
    predictor, index = struct.unpack_from("<hH", data)
    values = []
    for b in data[4:]:
        for code in (b&15, b>>4):
            predictor,index = update(predictor,index,code)
            values.append(predictor)
    return values


@lru_cache(maxsize=1)
def bank():
    ids = Path(__file__).with_name("themes.txt").read_text(encoding="ascii").splitlines()
    if sorted(VOICES) != sorted(ids):
        raise ValueError("Every theme needs its own sound")
    return {name: {event: encode(synth(name, event)) for event in EVENTS} for name in ids}


def emit(path):
    rows, raw = [], bytearray()
    for name, events in bank().items():
        sounds = []
        for data in events.values():
            if len(data) % 4 or len(data) > 2048:
                raise ValueError("SPU sound length out of range")
            sounds.append("{%d,%d}" % (len(raw)//4,len(data)//4))
            raw.extend(data)
        rows.append('    {"%s",{%s}},' % (name,','.join(sounds)))
    if len(raw) > 64*1024:
        raise ValueError("Sound bank exceeds 64 KiB")
    lines = ["// Generated by tools/chimes.py. Offsets and lengths are words.",
             "static const uint8_t samples[] __attribute__((aligned(32))) = {"]
    for i in range(0,len(raw),24):
        lines.append("    " + ",".join(map(str,raw[i:i+24])) + ",")
    lines += ["};", "static const voice_t voices[] = {", *rows, "};", ""]
    path.parent.mkdir(exist_ok=True,parents=True)
    path.write_text("\n".join(lines),encoding="ascii",newline="\n")
    print(f"SPU effects: {len(rows)} voices, {len(rows)*4} clips, {len(raw)} bytes")


def verify():
    seen = set()
    scores = []
    for name, events in bank().items():
        for event, data in events.items():
            assert data not in seen, (name,event)
            seen.add(data)
            samples = synth(name,event)
            ref = decode(data)
            assert len(ref)==len(samples) and max(map(abs,ref))<31000
            assert ref[0]==0 and abs(ref[-1])<=96, (name,event,ref[-1])
            assert len(ref) < RATE*.14
            noise = sum((a-b)**2 for a,b in zip(ref,samples))
            scores.append((10*math.log10(sum(x*x for x in samples)/noise),name,event))
    snr, name, event = min(scores)
    assert snr > 23, (snr, name, event)
    mean = sum(row[0] for row in scores) / len(scores)
    print(f"SPU effects PASS: {len(seen)} distinct clips, minimum SNR {snr:.2f} dB "
          f"({name} {event}), mean {mean:.2f} dB")


if __name__=="__main__":
    if sys.argv[1:] == ["--test"]:
        verify()
    else:
        emit(Path(sys.argv[1]))
