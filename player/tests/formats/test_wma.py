"""WMA Standard, Pro and Lossless in ASF files against ffmpeg.

ffmpeg writes WMA 1 and 2 alone, with one plain kind of block and packet. The
other fixtures come from the writers below: packets with several payloads and
fragments, and random but valid streams with everything the codecs can do."""
import os
import random
import re
import shutil
import struct
import subprocess
import uuid
from functools import lru_cache, partial
from pathlib import Path

import numpy as np

from common import DECODE, HERE, SAMPLES, SAN, WORK, check, decode, ff, fuzz, info, reference, snr, source, stress
from lossless import FORMATS, GCC, MASKS, SIDES, build, mix

WMA = FORMATS / "wma"
V1, V2, PRO, LOSSLESS, VOICE = 0x160, 0x161, 0x162, 0x163, 0x0a


# Bits and code books

class Bits:
    def __init__(self):
        self.parts, self.n = [], 0

    def put(self, value, n=1):
        if n:
            self.raw(format(int(value) & (1 << n) - 1, f"0{n}b"))

    def raw(self, text):
        self.parts.append(text)
        self.n += len(text)

    def __str__(self):
        return "".join(self.parts)


@lru_cache(None)
def tables():
    """The arrays in the headers of the decoder."""
    out = {}
    for name in ("wmadata.h", "wmaprodata.h"):
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", (WMA / name).read_text(), flags=re.S)
        for key, inner, body in re.findall(r"(\w+)\[\w+\](\[\w+\])? = \{(.*?)\};", text, re.S):
            rows = re.findall(r"\{([^{}]*)\}", body) if inner else [body]
            rows = [[int(v, 0) for v in re.findall(r"-?\w+", row)] for row in rows]
            out[key] = rows if inner else rows[0]
    return out


def codes(lens, symbols):
    """The codes of a complete tree follow from their lengths."""
    out, code = {}, 0
    for n, symbol in zip(tables()[lens], tables()[symbols]):
        out[symbol] = format(code >> 32 - n, f"0{n}b")
        code += 1 << 32 - n
    assert code == 1 << 32
    return out


@lru_cache(None)
def run_codes(book):
    """{(run, level): code}, 0: escape, 1: end."""
    out = {}
    for symbol, code in codes(f"coef{book}_lens", f"coef{book}_symbols").items():
        key, level = symbol, 1
        if symbol > 1:
            symbol -= 2
            for runs in tables()[f"levels{book}"]:
                if symbol < runs:
                    break
                symbol -= runs
                level += 1
            key = symbol, level
        out[key] = code
    return out


def packed(bits, size):
    """A string of bits as size bytes."""
    assert len(bits) <= size * 8, f"{len(bits)} bits in {size} bytes"
    return int(bits.ljust(size * 8, "0"), 2).to_bytes(size, "big")


# ASF files

def guid(text):
    return uuid.UUID(text).bytes_le


HEADER = guid("75B22630-668E-11CF-A6D9-00AA0062CE6C")
DATA = guid("75B22636-668E-11CF-A6D9-00AA0062CE6C")
FILE_INFO = guid("8CABDCA1-A947-11CF-8EE4-00C00C205365")
STREAM = guid("B7DC0791-A9B7-11CF-8EE6-00C00C205365")
EXTENSION = guid("5FBF03B5-A92E-11CF-8EE3-00C00C205365")
EXT_STREAM = guid("14E6A5CB-C672-4332-8399-A96952065B5A")
CONTENT = guid("75B22633-668E-11CF-A6D9-00AA0062CE6C")
EXT_CONTENT = guid("D2D0A440-E307-11D2-97F0-00A0C95EA850")
LIBRARY = guid("44231C94-9498-49D1-A141-1D134E457054")
CRYPT = guid("2211B3FB-BD23-11D2-B4B7-00A0C955FC6E")
INDEX = guid("33000890-E5B1-11CF-89F4-00A0C90349CB")
AUDIO = guid("F8699E40-5B4D-11CF-A8FD-00805F5C442B")
VIDEO = guid("BC19EFC0-5B4D-11CF-A8FD-00805F5C442B")
SPREAD = guid("BFC3CD50-618F-11CF-8BB2-00AA00B4E220")
PLAIN = guid("20FB5700-5B55-11CF-A8FD-00805F5C442B")
RESERVED = guid("ABD3D211-A9BA-11CF-8EE6-00C00C205365")


def box(name, body):
    return name + struct.pack("<Q", 24 + len(body)) + body


class Stream:
    """objects: [(ms, data)]. extended: with an extended stream properties object, "inside" for the
    stream properties in it. spread: (span, virtual packet, virtual chunk)."""
    def __init__(self, tag, channels, rate, kbps, block, bits=16, extra=b"", number=1, objects=(), kind=AUDIO,
                 extended=False, spread=None, system=0):
        self.wave = struct.pack("<HHIIHHH", tag, channels, rate, round(kbps * 125), block, bits, len(extra)) + extra
        self.number, self.objects, self.kind, self.block = number, list(objects), kind, block
        self.extended, self.spread, self.system = extended, spread, system

    def properties(self):
        fix = struct.pack("<BHHHB", *self.spread, 1, 0) if self.spread else b""
        return box(STREAM, self.kind + (SPREAD if self.spread else PLAIN) +
                   struct.pack("<QIIHI", 0, len(self.wave), len(fix), self.number, 0) + self.wave + fix)

    def extension(self):
        name = "음성".encode("utf-16le")
        body = struct.pack("<QQIIIIIIIIHHQHH", 0, 0, 64000, 3000, 0, 64000, 3000, 0, 0, 2, self.number, 0, 0, 1,
                           bool(self.system))
        body += struct.pack("<HH", 0, len(name)) + name
        if self.system:
            body += PLAIN + struct.pack("<HI", self.system, 3) + b"abc"
        return box(EXT_STREAM, body + (self.properties() if self.extended == "inside" else b""))


def var(kind, value):
    """A field of 0, 1, 2 or 4 bytes."""
    size = (0, 1, 2, 4)[kind]
    assert not size or value < 1 << 8 * size
    return value.to_bytes(4, "little")[:size]


def lay(rnd, streams, size, preroll, most=63, single=0.0, compress=False, bare=0.0, ecc=True):
    """Data packets of size bytes for the objects of all streams. Returns them and [(ms, packet)] of
    the objects. most: payloads in a packet. single: share of packets without a payload count.
    bare: share of fragments without the replicated data."""
    queue = sorted(((ms, s.number, k, data, s) for s in streams for k, (ms, data) in enumerate(s.objects)),
                   key=lambda o: o[:3])
    out, starts, at, offset = [], [], 0, 0
    while at < len(queue):
        multiple = rnd.random() >= single
        # The sizes of the fields are drawn before it is known what must fit.
        kinds = {"length": rnd.choice((0, 2, 3)), "sequence": rnd.randrange(4), "padding": rnd.randrange(4),
                 "number": rnd.choice((1, 1, 2, 3)), "offset": rnd.choice((2, 3) if compress or max(len(o[3]) for o in queue) > 255 else (1, 2, 3)),
                 "size": rnd.choice((2, 3) if size > 255 else (1, 2, 3))}
        room = size - 3 * ecc - 2 - 12 - 6 - multiple
        limit = rnd.randint(1, most) if multiple else 1
        body, count, time = b"", 0, queue[at][0]
        while at < len(queue) and count < limit:
            ms, number, k, data, s = queue[at]
            head = 1 + (0, 1, 2, 4)[kinds["number"]] + (0, 1, 2, 4)[kinds["offset"]] + 1
            tail = (0, 1, 2, 4)[kinds["size"]] if multiple else 0
            if compress and not offset and len(data) < 256:
                # Whole objects at even times in one payload
                step = queue[at + 1][0] - ms if at + 1 < len(queue) else 0
                pack, n = b"", 0
                while (at + n < len(queue) and queue[at + n][1] == number and queue[at + n][0] == ms + n * step and n < 9
                       and step < 256 and len(body) + head + 1 + tail + len(pack) + 1 + len(queue[at + n][3]) <= room):
                    pack += bytes([len(queue[at + n][3])]) + queue[at + n][3]
                    n += 1
                if not n:
                    break
                body += bytes([number | 128]) + var(kinds["number"], k & 255) + var(kinds["offset"], ms + preroll)
                body += bytes([1, step]) + (var(kinds["size"], len(pack)) if multiple else b"") + pack
                starts += [(o[0], len(out)) for o in queue[at:at + n] if o[4] is streams[0]]
                at += n
                count += 1
                continue
            more = struct.pack("<II", len(data), ms + preroll) + bytes(s.system)
            if offset and rnd.random() < bare:
                more = b""
            space = room - len(body) - head - len(more) - tail
            if space < 1 or (body and space < 40):
                break
            take = min(space, len(data) - offset)
            if take > 60 and rnd.random() < 0.1:
                take = rnd.randint(30, take)
            body += bytes([number | 128]) + var(kinds["number"], k & 255) + var(kinds["offset"], offset)
            body += bytes([len(more)]) + more + (var(kinds["size"], take) if multiple else b"") + data[offset:offset + take]
            if not offset and s is streams[0]:
                starts.append((ms, len(out)))
            offset += take
            count += 1
            if offset == len(data):
                at, offset = at + 1, 0
        fields = lambda: 3 * ecc + 2 + 6 + multiple + sum((0, 1, 2, 4)[kinds[f]] for f in ("length", "sequence", "padding"))
        rest = size - fields() - len(body)
        padding, length = rest, size
        if kinds["padding"] == 0 or (kinds["padding"] == 1 and rest > 255):
            # Padding that is not counted has to show in the length of the packet.
            if kinds["length"] and rnd.random() < 0.5:
                padding = min(rest, 255) if kinds["padding"] else 0
                length = size - rest + padding
            else:
                kinds["padding"] = 2
                rest = padding = size - fields() - len(body)
        packet = b"\x82\0\0" if ecc else b""
        packet += bytes([multiple | kinds["sequence"] << 1 | kinds["padding"] << 3 | kinds["length"] << 5,
                         1 | kinds["offset"] << 2 | kinds["number"] << 4 | 1 << 6])
        packet += var(kinds["length"], length) + var(kinds["sequence"], len(out) & 255) + var(kinds["padding"], padding)
        packet += struct.pack("<IH", time + preroll, 100)
        if multiple:
            packet += bytes([count | kinds["size"] << 6])
        packet += body
        out.append(packet + rnd.randbytes(size - len(packet)))
    return out, starts


def asf(path, streams, frames, size=3000, preroll=1500, seed=1, live=False, index=None, objects=(), extra=(), lose=None, **how):
    """Writes a file whose first stream has frames samples. index: "good" or "bad". objects: more of
    them for the header, extra: for the header extension. lose: range of packets to drop."""
    rnd = random.Random(seed)
    packets, starts = lay(rnd, streams, size, preroll, **how)
    if lose:
        packets = [p for k, p in enumerate(packets) if k not in lose]
    rate = struct.unpack_from("<I", streams[0].wave, 4)[0]
    play = 0 if live else -(-frames * 10 ** 7 // rate) + preroll * 10000
    file_id = bytes(range(16))
    inner = b"".join([s.extension() for s in streams if s.extended] + list(extra))
    head = [box(FILE_INFO, file_id + struct.pack("<QQQQQQIIII", 0, 0, 0 if live else len(packets), play, play, preroll,
                                                 1 if live else 2, size, size, 128000))]
    head += [s.properties() for s in streams if s.extended != "inside"] + list(objects)
    head.append(box(EXTENSION, RESERVED + struct.pack("<HI", 6, len(inner)) + inner))
    rnd.shuffle(head)
    body = b"".join(head)
    data = b"".join(packets)
    out = HEADER + struct.pack("<QIBB", 30 + len(body), len(head), 1, 2) + body
    out += DATA + struct.pack("<Q", 50 if live else 50 + len(data)) + file_id
    out += struct.pack("<QH", 0 if live else len(packets), 0x101) + data
    if index:
        step, entries = 1000, []
        for t in range(0, starts[-1][0] + preroll + step, step):
            at = max([p for ms, p in starts if ms + preroll <= t], default=0)
            entries.append(at if index == "good" else rnd.choice((0, at // 2, len(packets) - 1, 1 << 30)))
        out += box(INDEX, file_id + struct.pack("<QII", step * 10000, 1, len(entries)) +
                   b"".join(struct.pack("<IH", p, 1) for p in entries))
    path.write_bytes(out)
    return path


# WMA 1 and 2

class Std:
    """Random frames. more: 0 to 3 for more block sizes, None for a single one. high: where noise
    coding begins in percent, book: code books. Both follow from rate and kbps."""
    def __init__(self, seed, tag, rate, channels, kbps, book, high=None, lsp=False, more=None, reservoir=True):
        self.rnd = random.Random(seed)
        self.tag, self.rate, self.channels, self.kbps, self.high, self.lsp = tag, rate, channels, kbps, high, lsp
        self.reservoir, self.books = reservoir, [run_codes(2 * book + k) for k in range(2)]
        self.version = 1 if tag == V1 else 2
        self.bits = 9 if rate <= 16000 else 10 if rate <= 22050 or (rate <= 32000 and tag == V1) else 11
        self.n = 1 << self.bits
        self.sizes = 1
        flags = (not lsp) | reservoir << 1
        if more is not None:
            self.sizes = min(more + (3 if kbps * 1000 >= 32000 * channels else 1), self.bits - 7) + 1
            flags |= 4 | more << 3
        self.extra = struct.pack("<HH", 0, flags) if tag == V1 else struct.pack("<IHI", 0, flags, 0)
        self.scales, self.gains = codes("scale_lens", "scale_values"), codes("hgain_lens", "hgain_values")
        self.bands = [self.widths(k) for k in range(self.sizes)]
        self.last = self.now = 0
        # The last block is a long one: behind a short one ffmpeg repeats old samples.
        self.closing = False
        self.ready = [False] * channels
        self.offset_bits = int(np.log2(int(kbps * 1000 / channels / rate * self.n / 8 + 0.5))) + 5

    def widths(self, k):
        """Band widths of a block size, of the bands with noise, and the end of the coefficients."""
        n, a, bands, last = self.n >> k, self.bits - 7 - k, [], 0
        group = next((g for g in (44100, 32000, 22050) if self.rate >= g), None)
        if self.version == 2 and a < 3 and group:
            row = tables()[f"exponent_band_{group}"][a]
            bands = row[1:row[0] + 1]
        else:
            for i, freq in enumerate(tables()["critical_freqs"]):
                at = (n * 2 * freq + self.rate // 2) // self.rate if self.version == 1 else (
                    n * 2 * freq + self.rate * 2) // (4 * self.rate) * 4
                if at > n or i == 24:
                    at = n
                if at > last or self.version == 1:
                    bands.append(at - last)
                last = at
                if at == n:
                    break
        end, high, at = self.n - self.n * 9 // 100 >> k, [], 0
        for width in bands if self.high else ():
            low = max(at, (n * self.high * 2 + 100) // 200)
            at += width
            if min(at, end) > low:
                high.append(min(at, end) - low)
        return bands, high, end

    def frame(self, first, phase, limit):
        """The bits of a frame, at most limit. first: it is the first to begin in its block. phase:
        place in a byte."""
        before = self.last, self.now, list(self.ready)
        for self.thin in (1, 0.5, 0.25, 0.12, 0.06, 0.03, 0.01):
            self.last, self.now, self.ready = before[0], before[1], list(before[2])
            bits = self.draw(first, phase)
            if len(bits) <= limit:
                return bits
        raise AssertionError("no frame is short enough")

    def draw(self, first, phase):
        b, at = Bits(), 0
        while at < self.n:
            k = self.now
            at += self.n >> k
            if self.sizes > 1:
                size = (self.sizes - 1).bit_length()
                fit = [j for j in range(self.sizes) if at % (self.n >> j) == 0]
                self.now = fit[0] if self.closing else self.rnd.choice(fit)
                if first:
                    b.put(self.last, size)
                    b.put(k, size)
                b.put(self.now, size)
                first = False
            self.block(b, k, phase)
            self.last = k
        return str(b)

    def block(self, b, k, phase):
        rnd, n, channels = self.rnd, self.n >> k, self.channels
        bands, high, end = self.bands[k]
        side = channels == 2 and rnd.random() < 0.5
        if channels == 2:
            b.put(side)
        # The place in the noise only matches that of ffmpeg if nothing is left out.
        coded = [self.high is not None or rnd.random() < 0.9 for _ in range(channels)]
        for c in coded:
            b.put(c)
        if not any(coded):
            return
        few = not k and rnd.random() < 0.1
        gain = rnd.randint(126, 131) if few else rnd.randint(88, 98) - 5 * k
        if self.version == 1:
            gain -= 5 * (self.bits - k - 1) // 2 * 2 // 2 + (self.bits - k) // 2
        for left in range(gain - 1, -1, -127):
            b.put(min(left, 127), 7)
        count = [end - (3 if self.version == 1 else 0)] * channels
        if self.high is not None:
            filled = [[c and rnd.random() < 0.6 for _ in high] for c in coded]
            for ch in range(channels):
                for i, on in enumerate(filled[ch] if coded[ch] else ()):
                    b.put(on)
                    count[ch] -= high[i] * on
            for ch in range(channels):
                level = None
                for on in filled[ch]:
                    if on and level is None:
                        level = min(gain - 8, 108)
                        b.put(level + 19, 7)
                    elif on:
                        step = max(-18, min(18, min(gain - 8, 108) - level + rnd.randint(-9, 9)))
                        level += step
                        b.raw(self.gains[step + 18])
        fresh = not k or rnd.random() < 0.4 or not all(r for r, c in zip(self.ready, coded) if c)
        if k:
            b.put(fresh)
        for ch in range(channels):
            if fresh and coded[ch]:
                self.ready[ch] = True
                self.curve(b, bands)
        limit = next((bits for top, bits in ((15, 13), (32, 12), (40, 11), (45, 10)) if gain < top), 9)
        for ch in range(channels):
            if coded[ch]:
                self.levels(b, self.books[ch and side], count[ch], limit, 3 if few else None)
            if self.version == 1 and channels == 2:
                b.put(0, -(phase + b.n) % 8)

    def curve(self, b, bands):
        rnd = self.rnd
        if self.lsp:
            for i in range(10):
                b.put(rnd.randint(2, 5) if i in (0, 8, 9) else rnd.randint(6, 9), 3 if i in (0, 8, 9) else 4)
            return
        last, first = 36, 0
        if self.version == 1:
            last, first = rnd.randint(10, 41), 1
            b.put(last - 10, 5)
        for _ in bands[first:]:
            step = max(10, min(45, last + round(rnd.gauss(0, 4)))) - last
            last += step
            b.raw(self.scales[step + 60])

    def levels(self, b, book, count, limit, most):
        rnd, at, density = self.rnd, 0, self.rnd.choice((0.02, 0.1, 0.3, 0.8)) * self.thin
        while at < count:
            run = int(rnd.expovariate(density * (1 + 4 * at / count)) if most is None else rnd.randrange(count))
            if at + run >= count or most == 0:
                b.raw(book[1])
                return
            level = 1 + int(rnd.expovariate(0.7 + 2 * at / count)) if most or rnd.random() < 0.995 else rnd.randint(1, 30)
            if (run, level) in book and rnd.random() < 0.995:
                b.raw(book[run, level])
            else:
                b.raw(book[0])
                b.put(level, limit)
                b.put(run, self.bits)
            b.put(rnd.randrange(2))
            at += run + 1
            most = most and most - 1

    def blocks(self, size, count):
        """count frames in blocks of size bytes, as objects."""
        out, rest, open_, started, ended = [], "", False, 0, 0
        while not self.reservoir and started < count:
            self.closing = started >= count - 2
            out.append((started * self.n * 1000 // self.rate, packed(self.frame(not started, 0, size * 8), size)))
            started += 1
        head = 8 + self.offset_bits
        while self.reservoir and (started < count or open_):
            ms = int((ended + 0.2) * self.n * 1000 / self.rate)
            body, whole, room = rest, 0, size * 8 - head
            assert len(rest) <= room, "a frame in three blocks"
            ended += open_
            offset, rest, open_ = len(rest), "", False
            while len(body) < room and started < count:
                self.closing = started >= count - 2
                frame = self.frame(not whole, (head + len(body)) % 8, (1 << self.offset_bits) - 1)
                started += 1
                # The last one always ends in the next block, maybe without any bits there.
                open_ = len(body) + len(frame) >= room
                body, rest = body + frame, frame[room - len(body):] if open_ else ""
                whole += not open_
            ended += whole
            assert whole < 15
            b = Bits()
            b.put(len(out), 4)
            b.put(whole + 1, 4)
            b.put(offset, self.offset_bits)
            out.append((ms, packed(str(b) + body[:room], size)))
        return out

    def file(self, name, size, count, **how):
        stream = Stream(self.tag, self.channels, self.rate, self.kbps, size, 16, self.extra, objects=self.blocks(size, count))
        return asf(WORK / name, [stream], (count - 1) * self.n, **how)


# WMA Pro and Lossless

def cut(b, rnd, channels, n, least, same, write):
    """Cuts the channels of a frame into tiles and writes them. write(b, start) picks a length.
    Returns [(channels, length)] in the order in which they are sent."""
    done, sizes, low, users = [0] * channels, [[] for _ in range(channels)], 0, channels
    while low < n:
        ready = [c for c in range(channels) if done[c] == low]
        has = ready
        if not (same or users == 1 or low == n - least):
            has = [c for c in ready if rnd.random() < 0.6] or [rnd.choice(ready)]
            for c in ready:
                b.put(c in has)
        length = least if low == n - least else write(b, low)
        low += length
        for c in range(channels):
            if c in has:
                done[c] += length
                sizes[c].append(length)
            elif done[c] <= low:
                if done[c] < low:
                    users, low = 0, done[c]
                users += 1
    done, order = [0] * channels, []
    while min(done) < n:
        start = min(done)
        length = sizes[done.index(start)][0]
        has = [c for c in range(channels) if done[c] == start and sizes[c][0] == length]
        for c in has:
            done[c] += sizes[c].pop(0)
        order.append((has, length))
    return order


class Framed:
    """What Pro and Lossless share: frames of any length, in blocks that they cross. prefix: they
    tell their length. stuffed: without it zeros and a one end them. junk: share of the frames that
    end their block early."""
    prefix, stuffed, junk, long = True, False, 0.0, False

    def blocks(self, size, count):
        rnd, bits = self.rnd, size.bit_length() + 3
        room, out, rest, made = size * 8 - 6 - bits, [], "", 0
        while made < count or rest:
            assert self.long or len(rest) <= room, "a frame in three blocks"
            ms, told, body, rest = made * self.n * 1000 // self.rate, min(len(rest), (1 << bits) - 1), rest[:room], rest[room:]
            restart = stop = False
            while not rest and not stop and len(body) < room and made < count:
                first = len(body) == told
                restart |= first and self.begin()
                made += 1
                stop = made == count or rnd.random() < self.junk
                frame = self.frame(made == 1, made == count)
                if self.prefix:
                    assert len(frame) + bits + 2 < 1 << bits, "frame too long"
                    frame = format(len(frame) + bits + 2, f"0{bits}b") + frame + "1"
                elif self.stuffed:
                    frame += "0" * rnd.choice((0, 0, 3)) + "1"
                # The last bit: does another one begin in the same packet?
                whole = len(body) + len(frame) + 1 < room
                frame += "01"[whole and not stop]
                body, rest = (body + frame)[:room], (body + frame)[room:]
            if stop and not rest and made < count:
                body += format(rnd.getrandbits(room), f"0{room}b")[len(body):]
            b = Bits()
            b.put(len(out), 4)
            b.put(restart)
            b.put(0)
            b.put(told, bits)
            out.append((ms, packed(str(b) + body, size)))
        return out

    def begin(self):
        return True

    def file(self, name, size, count, **how):
        mask = MASKS[self.channels] if self.mask is None else self.mask
        extra = struct.pack("<HIIIHH", self.depth, mask, 0, 0, self.flags, self.tail)
        kbps = size * 8 / (self.n / self.rate) / 1000
        stream = Stream(self.tag, self.channels, self.rate, kbps, size, self.depth, extra, objects=self.blocks(size, count))
        return asf(WORK / name, [stream], count * self.n - self.late - self.trim, **how)

    def trims(self, b, first, last):
        """What to leave out at the start (Pro only) and at the end."""
        self.trim = self.rnd.randrange(self.n) if last else 0
        b.put(first or last)
        if first or last:
            for on, value in ((first, self.n), (last, self.trim)):
                b.put(on)
                if on:
                    b.put(value, self.n.bit_length())


class Lms:
    """An adaptive filter of the lossless codec, from samples to residues."""
    def __init__(self, order, scale, coefs, depth):
        self.order, self.scale, self.top, self.unit = order, scale, (1 << depth - 1) - 1, 2
        self.coef, self.age = np.zeros(order, "i8"), np.ones(order, "i8")
        self.coef[:len(coefs)] = coefs
        self.age[:order // 8], self.age[:order // 16] = 2, 8
        self.x = self.signs = np.zeros(order, "i8")     # The newest first

    def slow(self):
        if self.unit == 2:
            self.unit, self.signs = 1, self.signs // 2

    def run(self, values):
        n, order, scale, coef, age = len(values), self.order, self.scale, self.coef, self.age
        x = np.concatenate((np.clip(values, ~self.top, self.top)[::-1], self.x))
        signs = np.concatenate((np.sign(values)[::-1] * self.unit, self.signs))
        out = []
        for at, v in zip(range(n, 0, -1), values.tolist()):
            total = int(coef @ x[at:at + order]) + (1 << scale >> 1)
            v -= (total + (1 << 31) & 0xffffffff) - (1 << 31) >> scale
            out.append(v)
            if v:
                coef += signs[at:at + order] * age if v > 0 else signs[at:at + order] * -age
        self.x, self.signs = x[:order], signs[:order]
        return np.array(out)


class Lossless(Framed):
    """Random residues, with one slow filter for each channel. More of them would add up to more
    than 16 or 24 bits, where every decoder overflows in its own manner. No encoder does that."""
    tag, late, tail, mask, steps, filters = LOSSLESS, 0, 0, None, (1, 1, 1, 3), (1,)
    scales, slow, told = (15,), 15, 0.3

    def __init__(self, seed, rate, channels, depth, split=0, drc=False, resize=0, orders=(16, 32, 256), quiet=1.0,
                 speed=0, same=0.5, prefix=False, **how):
        self.rnd = random.Random(seed)
        self.rate, self.channels, self.depth, self.orders, self.quiet, self.same = rate, channels, depth, orders, quiet, same
        bits = 9 if rate <= 16000 else 10 if rate <= 22050 else 11 if rate <= 48000 else 12
        self.n = 1 << bits + (0, 1, -1, -2)[resize]
        self.split, self.prefix, self.flags = split, prefix, prefix << 6 | drc << 7 | split << 3 | resize << 1 | speed << 8
        # ffmpeg only clears as many filters as there were before.
        self.filters = [self.rnd.choice(self.filters) for _ in range(channels)]
        self.fresh = True
        self.__dict__.update(how)

    def begin(self):
        self.fresh = self.fresh or self.rnd.random() < 0.3
        return self.fresh

    def frame(self, first, last):
        b, rnd, least = Bits(), self.rnd, self.n >> self.split

        def write(b, start):
            count = rnd.randint(1, (self.n - start) // least)
            b.put(count - 1, self.split)
            return count * least
        same = rnd.random() < self.same
        b.put(same)
        order = cut(b, rnd, self.channels, self.n, least, same or not self.split, write)
        if self.flags & 0x80:
            b.put(rnd.randrange(256), 8)
        self.trims(b, False, last)
        for _, length in order:
            self.tile(b, length)
        return str(b)

    def setup(self, b):
        rnd, channels = self.rnd, self.channels
        ac, self.side, mc = rnd.random() < 0.5, channels == 2 and rnd.random() < 0.6, rnd.random() < 0.7
        for on in (0, ac, self.side, mc):
            b.put(on)
        self.ac = self.mc = None
        if ac:
            order, scale = rnd.choice((1, 1, 2, 5, 16)), rnd.randint(5, 11)
            self.ac = [rnd.randrange((1 << scale) // (order + 1)) + 1 for _ in range(order)], scale     # Together below 1
            b.put(order - 1, 4)
            b.put(scale, 4)
            for v in self.ac[0]:
                b.put(v - 1, scale)
        if mc:
            order, scale, sent = rnd.choice((2, 2, 2, 4, 8, 32)), rnd.randint(self.slow, 15), rnd.random() < 0.3
            b.put(order // 2 - 1, 4)
            b.put(scale, 4)
            b.put(sent)
            older, now = [0] * (order * channels ** 2), [0] * (channels * (channels - 1) // 2)
            if sent:
                bits = rnd.randint(2, scale - (order * channels).bit_length())
                b.put(bits - 2, scale.bit_length())
                for part in (older, now):
                    part[:] = [rnd.randrange(1 << bits) for _ in part]
                    for v in part:
                        b.put(v, bits)
            self.mc = scale, older, now
        sent = rnd.random() < self.told
        b.put(sent)
        self.lms = []
        for filters in self.filters:
            orders = [rnd.choice(self.orders) for _ in range(filters)]
            scales = [rnd.choice(self.scales) for _ in range(filters)]
            b.put(filters - 1, 3)
            for order in orders:
                b.put(order // 8 - 1, 7)
            for scale in scales:
                b.put(scale, 4)
            self.lms.append([])
            for order, scale in zip(orders, scales):
                coefs = []
                if sent:
                    count, bits = rnd.randint(1, order), rnd.randint(8, scale + 2)
                    most = int((1 << bits - 2) * 0.8 / count)       # All of them together below 1
                    b.put(count - 1, (order - 1).bit_length())
                    b.put(bits - 2, scale.bit_length())
                    coefs = [rnd.randint(-most, most) for _ in range(count)]
                    for v in coefs:
                        b.put(v, bits)
                    coefs = [v << scale + 2 - bits for v in coefs]
                self.lms[-1].append(Lms(order, scale, coefs, self.depth))
        self.average, step = rnd.randint(2, 7), rnd.choice(self.steps)
        b.put(self.average, 3)
        b.put(step - 1, 8)
        self.sums = [0] * channels

    def content(self, n, fresh):
        """Of a tile: is it plain samples, their low bits that are 0, numbers for each channel or None."""
        rnd = self.rnd
        raw, zeros = rnd.random() < 0.08, rnd.choice((0,) * 9 + (1, 4))
        size = rnd.choice((0.6, 20, 200)) * self.quiet * (1 << self.depth - 16) + 1
        out = []
        for _ in range(self.channels):
            values = np.random.default_rng(rnd.getrandbits(32)).laplace(0, size, n).round().astype(int).tolist()
            if rnd.random() < 0.2:
                values[rnd.randrange(1, n)] = rnd.randrange(1 << self.depth - 3)    # A long code
            out.append(values if raw or rnd.random() < 0.9 else None)
        return raw, zeros, out

    def tile(self, b, n):
        fresh, self.fresh = self.fresh, False
        b.put(fresh)
        if fresh:
            self.setup(b)
        raw, zeros, values = self.content(n, fresh)
        b.put(raw)
        if not raw:
            for v in values:
                b.put(v is not None)
            if self.flags & 0x100:
                b.put(0)
        b.put(zeros > 0)
        if zeros:
            b.put(zeros, 5)
        for ch, v in enumerate(values):
            if raw:
                bits = self.depth - zeros
                b.raw("".join(format(x & (1 << bits) - 1, f"0{bits}b") for x in v))
            elif v is not None:
                self.residue(b, ch, v, fresh)

    def residue(self, b, ch, values, fresh):
        rnd, shift, half, total = self.rnd, self.average, 1 << self.average, self.sums[ch]
        spike = rnd.random() < 0.1
        b.put(spike)
        if spike:
            b.put(rnd.randrange(len(values)), len(values).bit_length() - 1)
        if fresh:
            mean = min(1 << self.depth - 1, int(2 * sum(map(abs, values)) / len(values)) + 1)
            total = mean << shift + 1
            b.put(mean, self.depth)
            b.put(values[0], self.depth + self.side)
            values = values[1:]
        parts = []
        for v in values:
            v = v * 2 if v >= 0 else -v * 2 - 1
            mean = total + half >> shift + 1
            bits = (mean - 1).bit_length() if mean > 1 else 0
            high = v >> bits
            if high < 32:
                parts.append("1" * high + "0")
            else:
                more = max(1, (high - 32).bit_length())
                parts.append("1" * 32 + "0" + format(more - 1, "05b") + format(high - 32, f"0{more}b"))
            if bits:
                parts.append(format(v & (1 << bits) - 1, f"0{bits}b"))
            total += v - (total >> shift)
        b.raw("".join(parts))
        self.sums[ch] = total


class Encoder(Lossless):
    """The same for music: what it decodes to must be the source."""
    # The usual scales. ffmpeg takes sent coefficients as unsigned with one below 14.
    steps, filters, scales, slow, told = (1,), (1, 2, 3, 3, 8), (11, 12, 12, 13), 12, 0

    def content(self, n, fresh):
        if fresh:
            self.older = np.zeros((2, 16), "i8")
            self.last, self.moves = np.zeros(2 * 32, "i8"), np.zeros(2 * 32, "i8")
        x = self.pcm[:, self.at:self.at + n]
        self.at += n
        if self.rnd.random() < 0.05:
            return True, 0, x.tolist()
        if self.ac:
            coefs, scale = self.ac
            joined = np.concatenate((self.older, x), axis=1)
            self.older = joined[:, -16:]
            x = np.array([x[c] - (np.convolve(joined[c], [0] + coefs)[16:16 + n] >> scale) for c in range(2)])
        if self.side:
            side = x[1] - x[0]
            x = np.array([x[0] + (side >> 1), side])
        if self.mc:
            x = self.cross(x)
        out = []
        for c in range(2):
            v = x[c]
            if not v.any():
                out.append(None)
                continue
            for f in self.lms[c]:
                if not fresh:
                    f.slow()
                v = f.run(v)
            out.append(v.tolist())
        return False, 0, out

    def cross(self, x):
        """Predicts each channel from the last samples of both, the second from the first as well."""
        scale, older, now = self.mc
        size, half, top = len(older) // 2, 1 << scale >> 1, (1 << self.depth - 1) - 1
        coef, now = np.array(older).reshape(2, size), now[0]
        both = np.concatenate((x.T[::-1].reshape(-1), np.zeros(0, "i8")))
        last = np.concatenate((np.clip(both, ~top, top), self.last))
        moves = np.concatenate((np.sign(both), self.moves))
        sign = lambda v: (v > 0) - (v < 0)
        wrap = lambda v: (v + (1 << 31) & 0xffffffff) - (1 << 31)
        n, out, coded = x.shape[1], [[], []], [v.any() for v in x]
        for i, (l, r) in enumerate(x.T.tolist()):
            at = 2 * (n - i)
            h, m = last[at:at + size], moves[at:at + size]
            for c, v in enumerate((l, r)):
                if coded[c]:
                    v -= wrap(int(coef[c] @ h) + c * now * l + half) >> scale
                out[c].append(v)
                if v:
                    coef[c] += m * sign(v)
                    now += c * sign(v) * sign(l)
        self.last, self.moves = last[:64], moves[:64]
        self.mc = scale, coef.reshape(-1), [now]
        return np.array(out)


class Pro(Framed):
    tag, tail, stuffed = PRO, 0, True

    def __init__(self, seed, rate, channels, depth=24, split=0, drc=False, resize=0, prefix=True, mask=None, same=0.5,
                 level=0, **how):
        self.rnd = random.Random(seed)
        self.rate, self.channels, self.depth, self.mask, self.same, self.level = rate, channels, depth, mask, same, level
        self.bits = (9 if rate <= 16000 else 10 if rate <= 22050 else 11 if rate <= 48000 else 12 if rate <= 96000 else 13)
        self.bits += (0, 1, -1, -2)[resize]
        self.n = self.late = 1 << self.bits
        self.split, self.prefix, self.flags = split, prefix, prefix << 6 | drc << 7 | split << 3 | resize << 1
        self.bands = []
        for k in range(split + 1):
            n, ends = self.n >> k, []
            for freq in tables()["pro_critical_freqs"]:
                at = n * 2 * freq // rate + 2 & ~3
                if at > (ends or [0])[-1]:
                    ends.append(at)
                if at >= n:
                    break
            self.bands.append(max(1, len(ends)))
        self.scales, self.runs = codes("sf_lens", "sf_values"), codes("sf_rl_lens", "sf_rl_values")
        self.books = [codes(f"pro_coef{k}_lens", f"pro_coef{k}_symbols") for k in range(2)]
        self.fours, self.twos, self.ones = (codes(f"vec{k}_lens", f"vec{k}_symbols") for k in (4, 2, 1))
        self.__dict__.update(how)

    def frame(self, first, last):
        b, rnd, n, channels = Bits(), self.rnd, self.n, self.channels

        def write(b, start):
            k = rnd.choice([k for k in range(self.split + 1) if start % (n >> k) == 0])
            if self.split in (2, 4):
                b.put(k > 0)
                if k:
                    b.put(k - 1, self.split.bit_length() - 1)
            else:
                b.put(k, self.split.bit_length())
            return n >> k
        same = not self.split or rnd.random() < self.same
        if self.split:
            b.put(same)
        order = cut(b, rnd, channels, n, n >> self.split, same, write)
        if channels > 1:
            post = rnd.random() < 0.1
            b.put(post)
            if post:
                b.put(post)
                b.put(rnd.getrandbits(4 * channels ** 2), 4 * channels ** 2)
        if self.flags & 0x80:
            b.put(rnd.randrange(256), 8)
        self.trims(b, first, last)
        self.known = [False] * channels
        self.fresh = [True] * channels
        for users, length in order:
            self.tile(b, users, length)
        return str(b)

    def groups(self, b, users, bands):
        """Channel transforms: which channels belong together, and how."""
        rnd, left = self.rnd, list(users)
        b.put(0)
        for _ in range(len(users)):
            if not left:
                break
            group = left
            if len(left) > 2:
                group = [c for c in left if rnd.random() < 0.6] if _ < len(users) - 2 else left
                for c in left:
                    b.put(c in group)
            left = [c for c in left if c not in group]
            on = rnd.random() < 0.7
            if len(group) == 2:
                b.put(not on)
                if not on:
                    b.put(0)
            elif len(group) > 2:
                b.put(on)
                if on:
                    turns = len(group) > 6 or rnd.random() < 0.5
                    b.put(turns)
                    count = len(group) * (len(group) - 1) // 2 * 6 + len(group) if turns else 0
                    b.put(rnd.getrandbits(count) if count else 0, count)
            if on and len(group) > 1:
                everywhere = rnd.random() < 0.5
                b.put(everywhere)
                if not everywhere:
                    b.put(rnd.getrandbits(bands), bands)

    def tile(self, b, users, n):
        rnd, k = self.rnd, (self.n // n).bit_length() - 1
        bands = self.bands[k]
        fill = self.fill if hasattr(self, "fill") else rnd.choice((0,) * 8 + (2, 300))
        b.put(fill > 0)
        if 0 < fill < 4:
            b.put(fill, 2)
        elif fill:
            b.put(0, 2)
            b.put((fill - 1).bit_length(), 4)
            b.put(fill - 1, (fill - 1).bit_length())
        b.put(rnd.getrandbits(fill) if fill else 0, fill)
        b.put(0)
        if self.channels > 1:
            self.groups(b, users, bands)
        coded = {c: rnd.random() < 0.9 and fill < 1000 for c in users}
        for c in users:
            b.put(coded[c])
        if any(coded.values()):
            told, large = rnd.random() < 0.5, rnd.random() < 0.06
            b.put(told)
            vectors = {c: rnd.randrange(n // 4 + 1) * 4 if told else n for c in users}
            for c in users if told else ():
                b.put(vectors[c] // 4, n.bit_length() - 2)
            gain = self.depth * 6 - 14 + self.level + rnd.randint(-6, 6) - 3 * (11 - n.bit_length() + 1) - 95 * large
            step = gain - (90 * self.depth >> 4)
            if -32 < step < 31:
                b.put(step, 6)
            else:
                b.put(31 if step > 0 else -32, 6)
                step = step - 31 if step > 0 else -32 - step
                while step >= 31:
                    b.put(31, 5)
                    step -= 31
                b.put(step, 5)
            if len(users) > 1:
                width = rnd.randrange(4)
                b.put(width, 3)
                for _ in users:
                    on = rnd.random() < 0.4
                    b.put(on)
                    b.put(rnd.randrange(1 << width) if on else 0, width if on else 0)
            for c in users:
                self.factors(b, c, bands)
            for c in users:
                if coded[c]:
                    self.levels(b, self.random(n, large), vectors[c], told)
        for c in users:
            self.fresh[c] = False

    def factors(self, b, c, bands):
        rnd = self.rnd
        send = self.fresh[c] or not self.known[c] or rnd.random() < 0.6
        if not self.fresh[c]:
            b.put(send)
        if not send:
            return
        if not self.known[c]:
            step = rnd.randint(1, 4)
            b.put(step - 1, 2)
            last = 45 // step
            for _ in range(bands):
                value = max(0, min(60, last * step + round(rnd.gauss(0, 7)))) // step
                b.raw(self.scales[value - last + 60])
                last = value
            self.known[c] = True
            return
        at = 0
        while True:
            run, level = int(rnd.expovariate(0.4)), rnd.randint(1, 3) if rnd.random() < 0.9 else rnd.randint(4, 20)
            if at + run >= bands:
                break
            plus = rnd.randrange(2)
            if (run << 8 | level) in self.runs and rnd.random() < 0.95:
                b.raw(self.runs[run << 8 | level])
                b.put(plus)
            else:
                b.raw(self.runs[0])
                b.put(level << 6 | run << 1 | plus, 14)
            at += run + 1
        if at < bands:
            b.raw(self.runs[1 << 8])

    def random(self, n, large):
        """Levels that fall towards the high end, with a few that need more bits."""
        rnd = np.random.default_rng(self.rnd.getrandbits(32))
        x = np.arange(n) / n
        size = self.rnd.choice((0.5, 2, 8, 30)) * np.exp(-self.rnd.choice((2, 5, 12)) * x)
        v = np.trunc(rnd.laplace(0, 1, n) * size).astype("i8")
        if large:
            return (v * 60000 + rnd.integers(-99, 99, n)) * (rnd.random(n) < 60 / n)
        for i in rnd.integers(0, n, 2):
            v[i] = rnd.integers(-400, 400)
        return v

    def large(self, b, value):
        for lead, bits in (("0", 8), ("10", 16), ("110", 24), ("111", 31)):
            if value < 1 << bits:
                b.raw(lead)
                b.put(value, bits)
                return

    def levels(self, b, levels, vectors, told):
        rnd, n = self.rnd, len(levels)
        levels = levels.tolist()
        which = rnd.randrange(2)
        b.put(which)
        book, at, zeros, runs = self.books[which], 0, 0, False
        while (told or not runs) and at + 3 < vectors:
            four = levels[at:at + 4]
            size = [abs(v) for v in four]
            key = size[0] << 12 | size[1] << 8 | size[2] << 4 | size[3]
            if max(size) < 16 and key in self.fours:
                b.raw(self.fours[key])
            else:
                b.raw(self.fours[0xffff])
                for pair in (size[:2], size[2:]):
                    if max(pair) < 16 and (pair[0] << 4 | pair[1]) in self.twos:
                        b.raw(self.twos[pair[0] << 4 | pair[1]])
                        continue
                    b.raw(self.twos[0xffff])
                    for v in pair:
                        b.raw(self.ones[min(v, 100)])
                        if v >= 100:
                            self.large(b, v - 100)
            for v in four:
                if v:
                    b.put(v > 0)
                zeros = 0 if v else zeros + 1
                runs |= zeros > n >> 8
            at += 4
        for i in [i for i in range(at, n) if levels[i]]:
            run, level = i - at, abs(levels[i])
            if level < 256 and (run << 8 | level) in book and rnd.random() < 0.99:
                b.raw(book[run << 8 | level])
            else:
                b.raw(book[0])
                self.large(b, level)
                if not run:
                    b.put(0)
                elif run <= 4 and rnd.random() < 0.8 or run < 4:
                    b.put(0b10, 2)
                    b.put(run - 1, 2)
                else:
                    b.put(0b110, 3)
                    b.put(run - 4, (n - 1).bit_length())
            b.put(levels[i] > 0)
            at = i + 1
        if at < n:
            b.raw(book[1 << 8])


# Checks

def made(name, codec, rate, channels, kbps, seconds=4):
    """A file from ffmpeg's encoder."""
    path = WORK / f"wma_{name}.wma"
    ff("-i", source(rate, seconds, channels), "-c:a", codec, "-b:a", f"{kbps}k", path)
    return path


def arm(path):
    """The ARM build with its assembly must give the same samples as the host."""
    emulator = Path.home() / "qemu/root/usr/bin/qemu-arm"
    emulator = os.environ.get("QEMU") or (str(emulator) if emulator.exists() else shutil.which("qemu-arm"))
    if not emulator or not GCC.exists():
        return "ARM: SKIP, no qemu-arm or no ARM compiler"
    own = sorted(p for p in WMA.iterdir() if p.suffix in (".c", ".s"))
    root = HERE / "../.."
    program = build("wma.arm", [
        GCC, "-mcpu=arm946e-s+nofp", "-marm", "-O2", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-fshort-enums",
        "-DHAVE_TTA", "-Dtta_ops=wma_ops",      # The player of lossless_arm.c takes them for .tta
        *[f"-I{root / d}" for d in ("formats.twl/common", "engine", "codecs/helix", "common")], "-nostdlib",
        "-Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack", HERE / "lossless_arm.c",
        *[a for p in own for a in (["-x", "assembler-with-cpp", p, "-x", "none"] if p.suffix == ".s" else [p])],
        GCC.parent.parent / "arm-none-eabi/lib/thumb/arm946e-s/libc.a", "-lgcc"],
        own + sorted(WMA.glob("*.h")) + [HERE / "lossless_arm.c"])
    copy, outs = path.with_suffix(".tta"), [path.with_suffix(f".{k}") for k in ("arm", "host")]
    shutil.copy(path, copy)
    run = subprocess.run([emulator, "-cpu", "arm926", str(program), str(copy), str(outs[0])], capture_output=True, text=True)
    check(run.returncode == 0, f"ARM exit {run.returncode} {run.stderr[-300:]}")
    run = subprocess.run([DECODE, "raw", str(path), str(outs[1])], capture_output=True, text=True)
    check(run.returncode == 0, f"host exit {run.returncode}")
    a, b = (np.fromfile(o, "<i4") for o in outs)
    check(len(a) == len(b) and len(a) and np.array_equal(a, b), f"ARM differs from C, {len(a)} {len(b)}")
    for p in (copy, *outs):
        p.unlink()
    return "ARM equal"


def quiet(path):
    """ffmpeg reports each time stamp that it does not like."""
    return reference(path, before=("-loglevel", "fatal"))


def compare(path, floor, frames=None, ref=None, seek=3, damaged=16, cpu=True):
    """Against ffmpeg: length, level and noise. floor: least SNR in dB, None for equal bits. Then
    seeks, damaged copies and the ARM build."""
    pcm, fields = decode(path)
    ref = quiet(path) if ref is None else ref
    many = ref.shape[1] > 2
    if many:
        ref = mix(ref) if floor else mix(ref >> 8) << 8
    check(int(fields["frames"]) == len(pcm) and fields["gapless"] == "1", f"{len(pcm)} decoded of {fields}")
    check(len(pcm) == (len(ref) if frames is None else frames), f"length {len(pcm)}, expected {frames}, ffmpeg {len(ref)}")
    check(len(ref) >= len(pcm) * 0.9, f"ffmpeg stops at {len(ref)} of {len(pcm)}")
    level = 20 * np.log10(np.sqrt(np.mean((ref / 2 ** 31) ** 2)) + 1e-9)
    check(-60 < level < -3, f"level {level:.1f} dB")
    db = snr(pcm, ref)
    n = min(len(pcm), len(ref))
    if floor:
        check(db > floor, f"SNR {db:.1f} dB")
    else:
        off = np.flatnonzero((pcm[:n] != ref[:n]).any(axis=1))
        check(not len(off), f"{len(off)} of {n} samples differ, the first is {off[:1]}, {db:.1f} dB")
    if seek:
        s = stress(path, seek)
        # More channels are mixed before or behind the transform, whichever the frame before allows.
        check(s["worst"] <= (1e-7 if many else 0) and s["moved"] == 0, f"seek {s}")
    if damaged:
        fuzz(path, damaged)
    text = f"{fields['codec']} {fields['bits']} bit, level {level:.0f} dB, " + (f"SNR {db:.1f} dB" if floor else "bit exact")
    return f"{text}, {arm(path)}" if cpu else text


def encoded(name, codec, rate, channels, kbps, floor=95):
    path = made(name, codec, rate, channels, kbps)
    for mode in ("info", "probe"):
        f = info(path, mode)
        check((f["codec"], f["rate"], f["channels"]) == ("WMA", str(rate), str(channels)), str(f))
    return compare(path, floor)


def generated(name, coder, size, count, floor, args=(), how={}, alone=False, **more):
    """alone: ffmpeg cannot read the file. Then only parts that were muted would show an error."""
    c = coder(*args, **more)
    path = c.file(f"wma_{name}.wma", size, count, **how)
    length = count * c.n - (c.n if coder is Std else c.late + c.trim)
    if not alone:
        return compare(path, floor, length)
    pcm = decode(path)[0]
    silent = np.mean([not pcm[at:at + 128].any() for at in range(0, len(pcm), 128)])
    check(silent < 0.05, f"{silent:.0%} muted")
    compare(path, floor, length, pcm)
    return f"plays, {silent:.0%} silent, nothing to compare with"


def lossless(depth, seed, size, orders, level=0.0, **how):
    """Through an encoder and back."""
    count = 40
    pcm = scaled_source(depth, level)[:count * 2048]
    pcm[20000:29000, 1] = 0
    pcm[24000:29000, 0] = 0
    c = Encoder(seed, 44100, 2, depth, split=3, same=1, orders=orders, pcm=pcm.T, at=0, **how)
    path = c.file(f"wma_encoded{depth}.wma", size, count)
    want = (pcm << 32 - depth).astype("i4")[:len(pcm) - c.trim]
    share = path.stat().st_size / (len(pcm) * depth / 4)
    check(share < 0.95, f"the filters do not work, {share:.0%}")
    return f"{share:.0%} of the size, {compare(path, None, len(want), want)}, ffmpeg {'agrees' if np.array_equal(quiet(path), want) else 'differs'}"


def scaled_source(depth, decibel):
    pcm = reference(source(44100, 6)).astype("f8") * 10 ** (decibel / 20) / 2 ** (32 - depth)
    return pcm.round().astype("i8")


@lru_cache(None)
def parts(path):
    """The stream of a file from ffmpeg with its blocks as objects."""
    raw = path.with_suffix(".data")
    ff("-i", path, "-map", "0:a", "-c", "copy", "-f", "data", raw)
    head = path.read_bytes()[:4096]
    at = head.index(AUDIO) + 54
    tag, channels, rate, byte_rate, block, bits, more = struct.unpack_from("<HHIIHHH", head, at)
    extra = head[at + 18:at + 18 + more]
    data = raw.read_bytes()
    raw.unlink()
    n = 512 if rate <= 16000 else 1024 if rate <= 22050 else 2048
    objects = [(k * n * 1000 // rate, data[k * block:(k + 1) * block]) for k in range(len(data) // block)]
    return dict(tag=tag, channels=channels, rate=rate, kbps=byte_rate / 125, block=block, bits=bits, extra=extra), objects


def container(name, codec=("wmav2", 44100, 2, 96), video=False, second=False, spread=False, live=False, count=1, **how):
    """The same blocks in other packets must give the same samples."""
    plain = made(f"plain_{name}", *codec)
    want, fields = decode(plain)
    wave, objects = parts(plain)
    text = []
    for seed in range(count):
        rnd = random.Random(f"{name}{seed}")
        mine = dict(wave, number=rnd.randint(2, 126), objects=objects)
        if rnd.random() < 0.6:
            mine.update(extended=rnd.choice((True, "inside")), system=rnd.choice((0, 0, 4)))
        if spread:
            # Chunks of four blocks in turn, as one object
            block, chunk = wave["block"], wave["block"] // next(k for k in (4, 5, 3, 2, 7) if wave["block"] % k == 0)
            rows, mixed = block // chunk, []
            for k in range(0, len(objects) - 3, 4):
                data = b"".join(o[1] for o in objects[k:k + 4])
                order = [(row * 4 + col) * chunk for col in range(4) for row in range(rows)]
                mixed.append((objects[k][0], b"".join(data[at:at + chunk] for at in order)))
            mine.update(objects=mixed, spread=(4, block, chunk))
        streams = [Stream(**mine)]
        if video:
            frames = [(ms, rnd.randbytes(rnd.randint(1, 6000))) for ms in range(0, 4000, 40)]
            streams.append(Stream(0, 1, 1, 1, 1, number=127, objects=frames, kind=VIDEO))
        if second:      # One that cannot be played, and one without any data
            streams.append(Stream(0x55, 2, 44100, 128, 1, number=1, objects=[(ms, rnd.randbytes(400)) for ms in range(0, 4000, 26)]))
            streams.append(Stream(**dict(mine, number=128 - mine["number"] if mine["number"] != 64 else 65, objects=())))
        path = asf(WORK / f"wma_{name}{seed}.asf", streams, len(want), size=how.get("size") or rnd.choice((700, 2000, 5333, 16000)),
                   preroll=rnd.choice((0, 1500, 3000)), seed=seed, live=live, index=rnd.choice((None, "good", "bad")),
                   **{k: v for k, v in how.items() if k != "size"})
        pcm, f = decode(path)
        full = len(objects) // 4 * 4 if spread else len(objects)
        n = min(len(want), (full - 1) * (512 if wave["rate"] <= 16000 else 1024 if wave["rate"] <= 22050 else 2048))
        check(int(f["frames"]) == len(pcm) and (len(pcm) >= n if live else len(pcm) == n), f"{path.name}: length {len(pcm)} of {n}, {f}")
        n -= spread * 2048          # The end of the last block
        check(np.array_equal(pcm[:n], want[:n]), f"{path.name}: differs, {snr(pcm[:n], want[:n]):.1f} dB")
        s = stress(path, 1.5)
        check(s["worst"] == 0 and s["moved"] == 0, f"{path.name}: seek {s}")
        fuzz(path, 8)
        text.append(str(path.stat().st_size))
    return f"{count} files equal"


def gap():
    """Behind lost packets the music goes on at its place."""
    plain = made("plain_gap", "wmav2", 44100, 2, 96)
    want, _ = decode(plain)
    wave, objects = parts(plain)
    path = asf(WORK / "wma_gap.wma", [Stream(**wave, objects=objects)], len(want), size=2500, most=4, lose=range(8, 12))
    pcm, _ = decode(path)
    check(len(pcm) == len(want), f"length {len(pcm)} of {len(want)}")
    other = np.flatnonzero((pcm != want).any(axis=1))
    check(len(other) and other[-1] - other[0] < 9 * 2048, f"{len(other)} samples from {other[:1]} to {other[-1:]} differ")
    muted = (pcm[other[0]:other[-1]] == 0).all(axis=1).mean()
    check(muted > 0.5, f"only {muted:.0%} of the gap is silent")
    return f"{len(other)} samples lost"


def text16(text):
    return (text + "\0").encode("utf-16le")


def attributes(items, library):
    out = struct.pack("<H", len(items))
    for name, kind, value in items:
        name = text16(name)
        value = text16(value) if kind == 0 else struct.pack("<I", value) if kind == 3 else value
        out += (struct.pack("<HHHHI", 0, 0, len(name), kind, len(value)) + name + value if library else
                struct.pack("<H", len(name)) + name + struct.pack("<HH", kind, len(value)) + value)
    return box(LIBRARY if library else EXT_CONTENT, out)


def tags():
    wave, objects = parts(made("plain_tags", "wmav2", 44100, 2, 64))
    image = b"\xff\xd8\xff" + bytes(range(256)) * 30
    cover = lambda kind, data: ("WM/Picture", 1, bytes([kind]) + struct.pack("<I", len(data)) + text16("image/jpeg") + text16("앞면") + data)
    items = [("WM/AlbumTitle", 0, "음반"), ("WM/Genre", 0, "Jazz"), ("WM/TrackNumber", 3, 7), ("WM/PartOfSet", 0, "2/3"),
             ("replaygain_track_gain", 0, "-6.50 dB"), ("REPLAYGAIN_TRACK_PEAK", 0, "0.5"),
             ("WM/Other", 0, "x" * 500), cover(4, image[:99])]
    title, artist = text16("제목 하나"), text16("가수")
    content = box(CONTENT, struct.pack("<HHHHH", len(title), len(artist), 0, 0, 0) + title + artist)
    seen = None
    for library in (False, True):
        big = [attributes([cover(3, image)], True)]
        path = asf(WORK / f"wma_tags{library:d}.wma", [Stream(**wave, objects=objects)], 44100,
                   objects=[content] + ([] if library else [attributes(items, False)]),
                   extra=([attributes(items, True)] if library else []) + big)
        for mode in ("info", "probe"):
            f = info(path, mode)
            got = tuple(f[k] for k in ("title", "artist", "album", "genre", "track", "disc"))
            check(got == ("제목 하나", "가수", "음반", "Jazz", "7", "2"), str(f))
            at, size = map(int, f["art"].split(","))
            check(path.read_bytes()[at:at + size] == image, f"cover {f['art']}")
            check(seen is None or f["rg"] == seen, f"gain {f['rg']} {seen}")
            seen = f["rg"]
    check(seen.split(",")[0] not in ("0", ""), f"gain {seen}")
    fuzz(path, 40, path.read_bytes().index(DATA))
    return f"gain {seen}"


def refuses(path, text):
    for mode in ("info", "probe"):
        run = subprocess.run([SAN, mode, str(path)], capture_output=True, text=True)
        said = run.stdout + run.stderr[-300:]
        check(run.returncode and (mode == "probe" or text in said), f"{mode} without '{text}': {run.returncode} {said}")


def errors():
    wave, objects = parts(made("plain_errors", "wmav2", 44100, 2, 64))
    some = objects[:20]
    path = WORK / "wma_error.wma"
    crypt = box(CRYPT, struct.pack("<I", 4) + b"abcd" + struct.pack("<I", 4) + b"DRM\0" + bytes(8))
    refuses(asf(path, [Stream(**wave, objects=some)], 44100, objects=[crypt]), "DRM protected")
    refuses(asf(path, [Stream(**dict(wave, tag=VOICE), objects=some)], 44100), "WMA Voice not supported")
    refuses(asf(path, [Stream(**dict(wave, tag=0x55), objects=some)], 44100), "Unknown audio codec 0x55")
    refuses(asf(path, [Stream(**wave, objects=some, kind=VIDEO)], 44100), "No audio in this file")
    refuses(asf(path, [Stream(**dict(wave, channels=0), objects=some)], 44100), "Damaged header")
    path.write_bytes(asf(path, [Stream(**wave, objects=some)], 44100).read_bytes()[:200])
    refuses(path, "Damaged header")
    path.write_bytes(b"RIFF" + bytes(100))
    refuses(path, "Not an ASF file")
    # The low bit rates of WMA 10 Pro: nothing that an older decoder could play. Only a full open looks.
    c = Pro(5, 44100, 2, 16, fill=3000, tail=1)
    path = c.file("wma_error.wma", 1024, 20)
    run = subprocess.run([SAN, "info", str(path)], capture_output=True, text=True)
    check(run.returncode and "WMA 10 Pro low bit rate not supported" in run.stdout + run.stderr, run.stdout + run.stderr[-300:])
    return "9 messages"


class Long(Lossless):
    """The same frames in blocks of any size."""
    long, made = True, 0

    def begin(self):
        return self.fresh

    def frame(self, first, last):
        self.rnd = random.Random(self.made)
        self.made += 1
        bits = super().frame(first, last)
        self.fresh = self.made % 5 == 0
        return bits


def long_frames():
    """Frames that go on for more than two blocks, which ffmpeg cannot join."""
    got = []
    for size in (30000, 3000):
        c = Long(77, 44100, 2, 16)
        got.append(decode(c.file(f"wma_long{size}.wma", size, 30, single=0.3))[0])
        name = WORK / f"wma_long{size}.wma"
    check(np.array_equal(*got) and got[0].any(), f"lengths {len(got[0])} {len(got[1])}")
    s = stress(name, 1)
    check(s["worst"] == 0 and s["moved"] == 0, f"seek {s}")
    fuzz(name, 16, 1 << 20)
    return arm(name)


def down(path, ref):
    """The mix of a file with more channels, before ffmpeg clips them. Its header tells the speakers."""
    head = path.read_bytes()[:60000]
    channels, mask = struct.unpack_from("<2xH16xI", head, head.index(AUDIO) + 54)
    if channels <= 2:
        return ref
    raw = subprocess.check_output(["ffmpeg", "-v", "fatal", "-nostdin", "-i", str(path), "-map", "0:a:0", "-f", "f32le", "-"])
    speakers = [k for k in range(11) if mask >> k & 1]
    gain = np.array([[side[k] for k in speakers] for side in SIDES], "f8")
    sound = np.frombuffer(raw, "<f4").reshape(-1, channels) @ (gain / gain.sum(axis=1).max()).T
    return (np.clip(sound, -1, 1 - 2 ** -24) * 2 ** 31).astype("i4")


def real(folders, floor):
    """Files of the Windows encoders. They count and pack frames in ways that ours above cannot prove."""
    paths = sorted(p for f in folders.split() for p in (SAMPLES / "wma" / f).glob("*") if p.suffix.lower() in (".wma", ".asf"))
    if not paths:
        return f"SKIP, no files in {SAMPLES / 'wma'}: {folders}"
    worst = 999
    for path in paths:
        pcm, fields = decode(path, DECODE)
        ref = down(path, quiet(path))
        n = min(len(pcm), len(ref))
        check(n > 0 and abs(len(pcm) - len(ref)) <= 65536, f"{path.name}: length {len(pcm)}, ffmpeg {len(ref)}")
        db = snr(pcm, ref)
        check(db > floor if floor else np.array_equal(pcm[:n], ref[:n]), f"{path.name}: {db:.1f} dB")
        worst = min(worst, db)
        s = stress(path, 20)
        check(s["worst"] <= 1e-7 and s["moved"] == 0, f"{path.name}: seek {s}")
    return f"{len(paths)} files, {f'SNR {worst:.1f} dB' if floor else 'bit exact'}"


def cases():
    out = [(f"{codec} {rate} Hz {'mono' if channels == 1 else 'stereo'} {kbps}k", partial(encoded, f"{codec}_{rate}_{channels}_{kbps}", codec, rate, channels, kbps))
           for codec, rate, channels, kbps in (
               ("wmav2", 44100, 2, 192), ("wmav2", 48000, 2, 128), ("wmav2", 32000, 1, 48), ("wmav2", 22050, 2, 32),
               ("wmav2", 16000, 1, 24), ("wmav2", 11025, 1, 24), ("wmav2", 8000, 1, 24), ("wmav2", 44100, 2, 32),
               ("wmav1", 44100, 2, 128), ("wmav1", 32000, 2, 96), ("wmav1", 22050, 1, 32), ("wmav1", 8000, 1, 24))]
    std = lambda name, size, count, *args, floor=90, **more: out.append(
        (name, partial(generated, name.replace(" ", "_").replace("/", ""), Std, size, count, floor, args, **more)))
    std("v2 all block sizes", 4096, 90, 11, V2, 44100, 2, 128, 2, more=3)
    std("v2 long blocks 48k", 4096, 60, 12, V2, 48000, 2, 128, 2, more=None)
    std("v2 without a reservoir", 3000, 60, 13, V2, 44100, 1, 96, 2, more=0, reservoir=False)
    std("v2 noise 32k", 1500, 90, 14, V2, 44100, 2, 32, 0, high=40, more=2, floor=75)
    std("v2 second book", 2000, 90, 15, V2, 44100, 2, 48, 1, more=1)
    std("v2 noise 22 kHz mono", 1000, 90, 16, V2, 22050, 1, 20, 2, high=70, more=1, floor=75)
    std("v2 LSP 8 kHz", 700, 120, 17, V2, 8000, 1, 8, 2, lsp=True, more=0)
    std("v2 LSP noise 16 kHz", 700, 120, 18, V2, 16000, 1, 10, 2, high=50, lsp=True, more=0, floor=75)
    # ffmpeg mixes up the bands of version 1 if there is more than one block size.
    std("v1 all block sizes", 4096, 90, 21, V1, 44100, 2, 128, 2, more=3, alone=True)
    std("v1 noise 32k", 1500, 90, 22, V1, 44100, 2, 32, 0, high=40, floor=75)
    std("v1 mono 32 kHz", 2000, 90, 23, V1, 32000, 1, 64, 2, high=75, floor=75)
    ll = lambda name, size, count, *args, **more: out.append(
        (f"lossless {name}", partial(generated, "ll_" + name.replace(" ", "_").replace("/", ""), Lossless, size, count, None, args, **more)))
    ll("16/44.1 stereo", 12000, 50, 31, 44100, 2, 16)
    ll("16/44.1 tiles", 12000, 50, 32, 44100, 2, 16, split=3, junk=0.2, drc=True, prefix=True)
    ll("16/22 mono", 4000, 60, 33, 22050, 1, 16, split=4)
    ll("16/48 newer filters", 12000, 50, 34, 48000, 2, 16, split=1, speed=1, how=dict(single=0.5))
    ll("24/48 stereo", 32768, 50, 35, 48000, 2, 24, split=2, orders=(8, 16, 32, 256))
    ll("24/96 stereo", 32000, 40, 36, 96000, 2, 24, orders=(8, 16, 24), junk=0.1)
    ll("16/44.1 5.1", 60000, 60, 37, 44100, 6, 16, split=2, resize=2)
    ll("24/48 three channels", 50000, 40, 38, 48000, 3, 24, orders=(8, 16, 32), prefix=True)
    out += [("lossless encoder 16 bit", partial(lossless, 16, 61, 8192, (16, 32, 32))),
            ("lossless encoder 24 bit", partial(lossless, 24, 62, 16384, (8, 16), -20))]
    ll("short frames", 8192, 90, 39, 44100, 2, 16, resize=2, split=3)
    pro = lambda name, size, count, *args, floor=90, **more: out.append(
        (f"pro {name}", partial(generated, "pro_" + name.replace(" ", "_").replace("/", ""), Pro, size, count, floor, args, **more)))
    pro("24/48 stereo", 4096, 70, 41, 48000, 2, split=4, drc=True)
    pro("16/44.1 stereo", 4096, 70, 42, 44100, 2, 16, split=3, junk=0.2)
    pro("without lengths", 4096, 70, 43, 44100, 2, 16, split=2, prefix=False, junk=0.1)
    pro("mono 16 kHz", 1024, 90, 44, 16000, 1, 16, split=2)
    pro("24/96 stereo", 8192, 40, 45, 96000, 2, split=5)
    # ffmpeg clips each channel, we the sum of them.
    pro("5.1 mixed tiles", 16384, 50, 46, 48000, 6, split=4, same=0.6, level=-14)
    pro("5.1 one tile", 16384, 40, 47, 44100, 6, resize=1, level=-14)
    pro("7.1", 16384, 40, 48, 48000, 8, split=3, same=0.8, level=-16, how=dict(single=0.5, bare=0.3))
    pro("three channels", 8192, 50, 49, 32000, 3, 16, split=1, resize=2, level=-10)
    out += [(f"ASF {name}", call) for name, call in (
        ("payloads and fragments", partial(container, "payloads", count=4, bare=0.2)),
        ("single payloads", partial(container, "single", count=2, single=1.0)),
        ("next to video", partial(container, "video", count=2, video=True, single=0.2)),
        ("more audio streams", partial(container, "second", second=True)),
        ("compressed payloads", partial(container, "packed", codec=("wmav2", 8000, 1, 24), count=3, compress=True, single=0.3)),
        ("spread", partial(container, "spread", codec=("wmav2", 44100, 2, 160), spread=True, count=2)),
        ("live", partial(container, "live", live=True, count=2)),
        ("without error correction", partial(container, "plain", ecc=False)),
        ("v1", partial(container, "v1", codec=("wmav1", 22050, 1, 32), count=2)))]
    out += [("lost packets", gap), ("tags", tags), ("errors", errors), ("frames in many blocks", long_frames)]
    out += [(f"real files, {name}", partial(real, *args)) for name, *args in (
        ("v1 and v2", "v1a std1 std2 std3 std4", 95), ("lossless", "lossless", None), ("Pro", "pro", 95))]
    return out
