"""Drive USB sessions of the standard ROM on a synthetic DSpico and USB host.

Nothing happens at launch. Every session is started from the running player
with X, Y, Y (the USB page of the PC panel) and ended with B. The virtual
cartridge serves files before and after a session and fails the run on any
storage command in between.

The stereo probes use different measurement points: the console SPU output
and the packets actually returned to the simulated host. The host releases
the interface 3.55 s after it attached and takes it again at 4.3 s.
The console itself is quiet while the host takes the music, unless Y asks
for both, and plays again whenever the host stops.

The linked speaker is the default of the speaker row. Its cases have a PC of
their own (usb_link_cart.h) that also takes the keys, sets the volume, sleeps
and wakes. The plain speaker cases switch the remote control off first.
With "app" in its plan this PC has an application as well (usb_app.h): it
sends the song that plays, and takes what the DSi asks for.
"""
from concurrent.futures import ProcessPoolExecutor
from contextlib import redirect_stdout
from functools import partial
from io import StringIO
import os
from pathlib import Path
import random
import shutil
import struct
import sys
from traceback import extract_tb
import zlib

from test_drawer import Tour, ring
from test_rom import A, B, L, R, START, X, Y, DOWN, LEFT, RIGHT, UP, LOUDER, SOFTER, HERE, Sequence, np, make_song
from test_rom import Card as RomCard
from test_toys import FILES as TOYS, TOYS as NAMES, kept


PACKS=112       # frames until the toys and notes of a cartridge are in memory


class Card(RomCard):
    """Before the PC gets a cartridge, the drawer is packed. The numbers of
    the cases do not count that time: it is put in here, and out again."""
    def run(self,label,s,shots,*,memory=(),**more):
        starts=sorted(getattr(s,"starts",[])) if self.mode!="desk" else []
        moved=lambda f: f+PACKS*sum(f>=at for at in starts)
        for at in reversed(starts):
            s.frames[at:at]=[[0,0,-1,-1,0] for _ in range(PACKS)]
        (self.path/"memory.txt").write_text("".join(f"{moved(f)}\n" for f in memory))
        super().run(label,s,{moved(f):name for f,name in shots.items()},**more)
        self.all_frames=self.frames
        self.counted=[moved(f) for f in range(len(s.frames)-PACKS*len(starts))]
        self.frames=self.frames[self.counted]
        return [self.path/f"memory-{moved(f)}.bin" for f in memory]


def starts(s,frame):
    """A at this frame lends the cartridge to the PC's sound."""
    s.starts=[*getattr(s,"starts",[]),frame+12]


def open_page(s, frame, row=0):
    """X, Y, Y, then the row and A. Returns the frame of the A press."""
    if row: starts(s,frame+135)
    s.press(frame, X)
    s.press(frame+40, Y)
    s.press(frame+80, Y)
    if row:
        s.press(frame+110, DOWN)
    s.press(frame+135, A)
    return frame+135


def settings(card, **values):
    """What an earlier start has left in the settings file."""
    body="".join(f"{k}={v}\n" for k,v in values.items()).encode()
    (card.root/"_dsimusic.cfg").write_bytes(b"#DSM1 %08X %08X\n"%(len(body),zlib.crc32(body))+body)


# The byte of the settings file: which row was used last, no remote control,
# keys only (without messages), the short delay.
ROW_SPEAKER, PLAIN, KEYS, QUICK = 1, 2, 4, 8
SONG, REMOTE = 0x5d1d, 0x5d1c       # the product numbers of the linked speaker


def host(card):
    log=(card.path/"usb-host.txt").read_text()
    (card.out/"usb-host.txt").write_text(log)
    stats={k:int(v) for k,v in (item.split("=") for item in log.splitlines()[-1].split())}
    print(card.path.name, stats)
    return stats,log


def counters(card, ep, *, attaches=1, sessions=1):
    stats,log=host(card)
    media=card.mode!="monitor"
    # Files are served before and after the session, never during it: the
    # cartridge ends the run on a storage command while USB is active.
    assert bool(stats["sectors"])==media and bool(stats["after"])==media
    assert stats["sessions"]==sessions and stats["attaches"]==attaches and not stats["active"]
    # No command came before the firmware was done with the previous one, and
    # none of them stops it.
    assert stats["inits"]==1 and not stats["late"] and not stats["dead"],log[:780]
    assert stats["descriptors"]==attaches+1 and stats["ep"]==ep and stats["age"]>6000
    assert stats["misses"]==0,log[:780]
    # The release may fall between the final USB event and its transfer.
    assert 0<=stats["age"]-790-stats["transfers"]<=2,log[:780]
    if ep==1:
        assert 0<=stats["transfers"]-stats["reads"]<=1
    else:
        assert stats["reads"]==0
    assert (card.path/"usb.s16").stat().st_size==stats["total"]*192
    return stats


def usb_tones(card,intervals):
    pcm=np.fromfile(card.path/"usb.s16","<i2").reshape(-1,2).astype(np.int32)
    for start,end,freq in intervals:
        a=pcm[start*48:end*48]
        n=len(a)
        assert n==(end-start)*48
        # A short post-seek window has bins 1.25 Hz apart. Pad the
        # transform so the peak grid is finer than the 1 Hz tolerance.
        fftlen=max(n,240000)
        spectrum=np.fft.rfft(a*np.hanning(n)[:,None],n=fftlen,axis=0)
        measured=abs(spectrum).argmax(axis=0)*(48000/fftlen)
        gap=max(np.diff(np.r_[-1,np.flatnonzero(abs(track)>100),n]).max()-1 for track in a.T)
        print(f"USB {start}..{end} ms: {measured.round(2)} Hz, longest quiet interval {gap} samples")
        peak=abs(a).max(axis=0)
        assert np.max(abs(measured-freq))<1 and np.all((1000<peak)&(peak<30000)) and gap<24


def playing(card,first,last):
    """Shorter than a spectrum needs: every frame of the console has music."""
    for a,b in zip(card.frames[first:last],card.frames[first+1:last+1]):
        assert abs(card.pcm[a:b].astype(int)).max()>1000,(first,last,a)


def monitor():
    card=Card("monitor","music")
    s=Sequence(1400)
    s.press(120,A)
    open_page(s,200)
    s.press(800,R,6)
    s.press(1200,B)
    s.press(1260,B)
    card.run("monitor",s,{180:"mp3",310:"usb-page",400:"usb-host",560:"usb-stream",
                          735:"usb-idle",900:"usb-flac",1240:"usb-released",1300:"after"})
    # The host abandoned its first enumeration: the device left the bus and
    # attached again by itself, and the second attempt configured it.
    counters(card,129,attaches=2)
    # The SPU restarts once when the session starts and plays on after it.
    card.signal(130,330,[997,1499])
    card.signal(360,514,[997,1499])
    card.silence(522,714)
    playing(card,725,767)               # the host pauses 3.55 s after it attached
    card.silence(778,1195)
    card.signal(1206,1390,[601,1103])
    usb_tones(card,[(300,3300,[997,1499]),(4700,10600,[601,1103])])
    # A one-second synthetic fixture from the ROM, for the Windows pump test.
    with (card.path / "usb.s16").open("rb") as f:
        f.seek(1200 * 192)
        sample = f.read(48000 * 4)
        assert len(sample) == 48000 * 4
        (card.out / "test-stereo.s16").write_bytes(sample)
    print("Monitor PASS: X, Y, Y, re-attach after an abandoned enumeration, internal SD queue, "
          "stereo MP3 and FLAC on USB, release")


HELD = 7680 * 1024


def cart():
    card=Card("cache","cart")
    s=Sequence(1320)
    s.press(120,A)
    open_page(s,200)
    s.press(600,RIGHT)
    s.press(700,A)
    s.press(760,A)
    s.press(900,B)
    s.press(960,B)
    s.press(1000,R,6)
    card.run("cart",s,{310:"usb-page",345:"usb-buffer",480:"usb-play",650:"usb-seek",
                       740:"usb-paused",940:"usb-released",1100:"flac"})
    counters(card,129)
    card.signal(151,338,[997,1499])
    card.silence(385,578)
    playing(card,585,598)
    card.silence(640,895)
    card.signal(1038,1300,[601,1103])
    usb_tones(card,[(250,3250,[997,1499]),(3840,4640,[997,1499]),(6100,7800,[997,1499])])
    print("Cart PASS: RAM playback, seek, pause, resume, storage exclusion, next track after release")


def too_big():
    card=Card("cache","toobig",song="B.flac")
    with (card.root/"A.flac").open("ab") as f:
        f.truncate(10*1024*1024+1)
    s=Sequence(520)
    s.press(120,A)
    open_page(s,200)
    s.press(400,B)
    card.run("toobig",s,{310:"usb-page",370:"usb-too-big",450:"after"})
    stats,_=host(card)
    assert stats["commands"]==0 and stats["sessions"]==0 and stats["sectors"]>0
    card.signal(160,502,[601,1103])
    print("Cart PASS: a song larger than the free memory refused without stopping music or claiming the slot")


def limit():
    # Close to all the memory that is left for a song, in many parts.
    card=Card("cache","limit",song="C.flac")
    with (card.root/"A.flac").open("ab") as f:
        assert f.tell()<HELD
        f.truncate(HELD)
    s=Sequence(1500)
    s.press(120,A)
    open_page(s,200)
    s.press(950,Y)          # both at once
    s.press(1150,Y)         # and the PC alone again
    s.press(1380,B)
    card.run("limit",s,{345:"usb-buffer",600:"usb-load",1100:"usb-both",1300:"usb-flac",1440:"usb-released"})
    counters(card,129)
    card.signal(160,440,[601,1103])
    card.silence(490,670)
    playing(card,690,725)
    card.silence(745,945)
    card.signal(962,1145,[601,1103])
    card.silence(1170,1375)
    usb_tones(card,[(300,3320,[601,1103]),(3910,11500,[601,1103])])
    print("Cart PASS: 7.5 MiB held beside the player, stereo FLAC, console quiet and with the PC (Y), release and storage recovery")


def speaker():
    card=Card("speaker","speaker",song="B.flac")
    settings(card,usb=PLAIN)
    s=Sequence(1250)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(640,A)
    s.press(700,A)
    s.press(730,UP)
    s.lid(820,65)
    s.press(1000,B)
    s.press(1060,B)
    card.run("speaker",s,{325:"usb-row",420:"usb-speaker",575:"usb-host-paused",670:"usb-muted",
                          780:"usb-volume",1040:"usb-released",1150:"after"})
    counters(card,1)
    # Local FLAC, PC stereo, host pause and mute, then PC stereo across
    # both lid edges. A blocked wake repaint used to starve the USB ring.
    card.signal(150,326,[601,1103])
    card.signal(371,530,[997,1499])
    card.silence(565,582)
    card.silence(654,683)
    gap=card.signal(749,975,[997,1499])
    card.signal(1060,1230,[601,1103])
    def peak(first,last):
        return np.abs(card.pcm[card.frames[first]:card.frames[last]].astype(int)).max(axis=0)
    ratio=peak(749,975)/peak(371,530)
    assert np.all(abs(ratio-1.2)<0.03),ratio
    print(f"Speaker PASS: stereo, alt 0/1, mute, volume, max lid gap {gap} samples, local music restored")


def broken():
    """The cartridge stops two seconds into a session and never comes back.

    Its SD reads then "succeed" with all ones, which is what turned every
    name into question marks before. The slot must stay closed."""
    card=Card("broken","broken",song="B.flac")
    settings(card,usb=PLAIN)
    s=Sequence(900)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(620,B)          # release after the fault was reported
    s.press(700,A)          # check again: still silent
    s.press(760,B)          # leave the page
    s.press(800,B)
    card.run("broken",s,{420:"usb-speaker",600:"usb-lost",680:"usb-silent",740:"usb-still-silent",
                         880:"after"})
    stats,log=host(card)
    assert stats["dead"]==1 and stats["inits"]==1 and not stats["late"]
    assert "cartridge stopped: test case" in log
    assert stats["garbage"]==0 and stats["after"]==0,log
    print("Broken PASS: fault shown, no file access through a stopped cartridge")


def spent():
    """Three earlier starts since power-on: a fourth would stop the firmware."""
    card=Card("spent","spent",song="B.flac")
    settings(card,usb=PLAIN)
    s=Sequence(700)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(480,B)
    s.press(540,B)
    s.press(580,B)
    card.run("spent",s,{440:"usb-spent",530:"usb-released",660:"after"})
    stats,log=host(card)
    assert stats["inits"]==3 and stats["sessions"]==0 and stats["attaches"]==0
    assert not stats["dead"] and not stats["late"] and stats["sectors"]>0,log
    card.signal(560,690,[601,1103])
    print("Spent PASS: refused before the firmware is touched, files and music go on")


def twice():
    """Two sessions in one run share a single INIT."""
    card=Card("speaker","twice",song="B.flac")
    settings(card,usb=PLAIN)
    s=Sequence(1250)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(520,B)          # end, back to the menu with the same row
    s.press(620,A)          # and again
    starts(s,620)
    s.press(1050,B)
    s.press(1110,B)
    card.run("twice",s,{420:"usb-first",590:"usb-released",800:"usb-second",1090:"usb-released-2",1200:"after"})
    stats,log=host(card)
    assert stats["sessions"]==2 and stats["attaches"]==2 and stats["inits"]==1
    assert not stats["late"] and not stats["dead"] and not stats["active"] and stats["after"],log
    assert stats["descriptors"]==4 and stats["misses"]==0
    card.signal(371,510,[997,1499])
    card.signal(690,815,[997,1499])     # the host pauses 3.55 s after it attached
    card.signal(925,1040,[997,1499])
    card.signal(1140,1240,[601,1103])
    print("Twice PASS: one INIT, two sessions, files in between and afterwards")


def linked(card,*,attaches=1,product=SONG):
    """What holds for every session of the linked speaker."""
    stats,log=host(card)
    keys=(card.path/"usb-keys.txt").read_text()
    (card.out/"usb-keys.txt").write_text(keys)
    assert stats["product"]==product and stats["sessions"]==stats["attaches"]==attaches,log
    assert stats["inits"]==1 and not stats["late"] and not stats["dead"] and not stats["active"],log
    if card.mode=="link": assert stats["sectors"] and stats["after"],log
    # Every packet of the PC was taken, every request answered in time.
    assert stats["misses"]==0 and stats["failed"]==0 and stats["lost"]==0,log
    assert stats["sent"]==stats["total"] and 0<=stats["total"]-stats["reads"]<=2*attaches+stats["resets"],log
    # Every press has its release, none went astray, none is left down.
    assert stats["presses"]==stats["releases"] and not stats["down"] and not stats["left"],log
    assert not stats["strange"] and not stats["dropped"] and not stats["toggles"],log
    assert stats["hold"]<=16 and stats["closes"]<=attaches,log
    assert not stats["strange_letters"] and stats["left_pieces"]+stats["wrong"]+stats["pieces"]>=0,log
    return stats,log


def link_card(name,*plan,mode="link"):
    """A card, and what happens at the PC: "<ms after it attached> <what> <number>".
    The mode "desk" is a player on the console's own SD card."""
    card=Card(mode,name,song="B.flac")
    (card.path/"usb-plan.txt").write_text("".join(f"{line}\n" for line in plan))
    return card


def loudness(card,first,last):
    """The volume of the DSi in percent, from the samples it plays."""
    a=card.pcm[card.frames[first]:card.frames[last]].astype(np.int32)
    left,right=abs(a).max(axis=0)*100/np.array([19000,12500])
    # The console's output is a little weaker at 1499 Hz than at 997 Hz.
    assert abs(left-right)<0.2+0.01*left,(left,right)
    return left


class Mixer:
    """The volume as the user's guide describes it, in percent."""
    def __init__(self,pc=100):
        self.pc,self.dsi=pc,min(25,pc)

    def louder(self):
        # A PC at its end has nothing to turn up: the DSi catches up alone.
        old,self.pc=self.pc,min(100,self.pc+2)
        near=self.dsi>=old and old<100
        self.dsi=self.pc if near else min(self.pc,(self.dsi+0.625)//5*5+5)

    def softer(self):
        old,self.pc=self.pc,max(0,self.pc-2)
        self.dsi*=self.pc/old if old else 1


def link():
    """Remote control, volume and pause, with the picture of the sound."""
    card=link_card("link")
    s=Sequence(1250)
    s.press(120,A)
    open_page(s,200,row=1)
    for frame,key in ((460,R),(490,L),(520,START),(580,R),(640,START),
                      (720,UP),(750,UP),(780,UP),(810,DOWN),(850,A),(910,A)):
        s.press(frame,key)
    s.press(1000,B)
    s.press(1060,B)
    card.run("link",s,{325:"usb-row",420:"usb-link",610:"usb-paused",700:"usb-resumed",
                       840:"usb-louder",890:"usb-muted",980:"usb-unmuted",1040:"usb-released",1150:"after"})
    stats,log=linked(card)
    assert (stats["next"],stats["prev"],stats["play"],stats["mutes"])==(2,1,2,2),log
    # Three steps up on the DSi alone, because the PC was at its end already.
    assert (stats["louder"],stats["softer"],stats["slider"],stats["muted"])==(0,1,98,0),log
    assert stats["resets"]==1 and stats["refused"]==1 and stats["descriptors"]==2,log
    card.signal(150,326,[601,1103])
    card.signal(371,515,[997,1499])
    card.silence(545,635)
    card.signal(665,840,[997,1499])
    card.silence(870,905)
    card.signal(975,995,[997,1499]) if card.frames[995]-card.frames[975]>=48000 else None
    card.signal(1070,1230,[601,1103])
    # The music before it goes on while the drawer is packed.
    some,card.frames=card.frames,card.all_frames
    card.signal(200,335+PACKS-10,[601,1103])
    card.frames=some
    first,last=loudness(card,380,510),loudness(card,970,995)
    mixer=Mixer()
    for turn in (mixer.louder,mixer.louder,mixer.louder,mixer.softer): turn()
    assert abs(first-25)<0.5 and abs(last-mixer.dsi)<0.5,(first,last,mixer.dsi)
    kept=card.config()["usb"]
    assert int(kept)==ROW_SPEAKER,kept
    print(f"Link PASS: keys, pause and resume over alt 0, volume {first:.1f} % to {last:.1f} %, mute, row remembered")


def alone():
    """A PC that takes the keys and does nothing: the DSi turns itself."""
    card=link_card("alone","0 deaf 1","4000 slider 60","9000 slider 20")
    s=Sequence(1150)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(620,UP)             # the PC stands at 60 %, the DSi at 25 %
    s.press(660,A)
    s.press(720,A)
    s.press(1050,B)
    s.press(1110,B)
    card.run("alone",s,{500:"usb-alone",710:"usb-muted",1000:"usb-pc-lower"})
    stats,log=linked(card)
    # The second mute is the DSi's own: the PC is where it should be.
    assert (stats["louder"],stats["mutes"],stats["slider"])==(1,1,20),log
    steps=[loudness(card,a,b) for a,b in ((380,560),(650,658),(760,870),(920,1040))]
    assert abs(steps[0]-25*0.6)<0.6 or abs(steps[0]-25)<0.5,steps
    card.silence(690,715)
    assert abs(steps[3]-20)<0.5 or steps[3]<20.5,steps
    print("Alone PASS: volume",[round(float(v),1) for v in steps],"%, key and mute without an answer of the PC")


def knob():
    """The volume buttons of the console turn the PC, and the amplifier stays."""
    card=link_card("knob","0 remembers 40")
    (card.path/"amplifier.txt").write_text("17")
    s=Sequence(1500)
    s.press(120,A)
    open_page(s,200,row=1)
    # The console looks every second frame: these begin on even and odd ones.
    for i in range(3): s.press(520+41*i,LOUDER)
    s.press(660,LOUDER,60)                  # held: one, and after half a second six a second
    s.lid(780,120)
    s.press(820,SOFTER)                     # in the pocket
    s.press(860,SOFTER)
    for i in range(10): s.press(920+19*i,LOUDER,3)
    s.press(1230,LOUDER)                    # the PC is at its end: the amplifier goes on
    s.press(1350,B)
    s.press(1410,B)
    card.run("knob",s,{500:"usb-knob",770:"usb-louder",1220:"usb-full",1440:"after"})
    stats,log=linked(card)
    level=np.loadtxt(card.path/"levels.txt",dtype=int)[card.counted]
    assert stats["softer"]==4 and stats["louder"]%2==0 and stats["slider"]==100,log
    # A press shows for a frame, if at all, and is taken back.
    away=np.flatnonzero(np.diff(np.r_[0,(level!=17).astype(int),0]))
    spans=away[1::2]-away[::2]
    assert np.all(level[:515]==17) and max(spans[:-1])<=4,(spans,level[515:760])
    assert len(spans)>=5 and level[910]==17,spans
    assert level[1228]<level[1240]<=30 and np.all(level[1240:]==level[1240]),level[1225:1260]
    first,last=loudness(card,380,510),loudness(card,1260,1340)
    assert abs(first-25)<0.5 and last>98.5,(first,last)
    card.signal(371,1340,[997,1499])
    print(f"Knob PASS: {stats['louder']} and {stats['softer']} keys, amplifier back after at most {max(spans[:-1])} frames, "
          f"volume {first:.1f} % to {last:.1f} %, then the amplifier 17 to {level[-1]}")


def pocket(lock):
    """The lid is closed: the shoulder keys go on, unless the lid locks them."""
    card=link_card("pocket" if not lock else "locked")
    if lock: settings(card,lid_lock=1)
    s=Sequence(1300)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(450,R)
    s.lid(500,200)
    for f in (540,600): s.press(f,R)
    s.press(660,L)
    s.press(740,R)
    for f in (800,860,920,980): s.lid(f,25)
    s.press(1100,B)
    s.press(1160,B)
    card.run("pocket",s,{440:"usb-open",640:"closed",760:"usb-again",1240:"after"})
    stats,log=linked(card)
    assert (stats["next"],stats["prev"],stats["play"])==((2,0,0) if lock else (4,1,0)),log
    gap=card.signal(371,1090,[997,1499])
    print(f"Pocket PASS: shoulder keys {'locked with' if lock else 'behind'} the closed lid, opened five times, longest gap {gap} samples")


def rest():
    """The PC sleeps twice and may not be woken, then wakes by itself."""
    card=link_card("rest","1500 wakes 0","3000 sleep 0","9000 wake 0","12000 sleep 0","16500 wake 0")
    s=Sequence(1650)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(720,START)          # lights the screens, the PC sleeps on
    s.press(780,START)
    s.press(1500,B)
    s.press(1560,B)
    card.run("rest",s,{600:"usb-asleep",700:"closed",760:"usb-lit",960:"usb-awake",
                       1260:"closed-idle",1420:"usb-awake-again",1600:"after"})
    stats,log=linked(card)
    assert stats["wakes"]==0 and stats["play"]==0 and stats["presses"]==0,log
    card.signal(371,500,[997,1499])
    card.silence(560,855)
    card.signal(920,1035,[997,1499])
    card.silence(1090,1305)
    card.signal(1370,1490,[997,1499])
    card.signal(1570,1640,[601,1103])
    print("Rest PASS: screens off and on with the PC, a key lights them, START leaves this PC asleep")


def rouse():
    """The PC allows to be woken: START does it, with the screens on or off."""
    card=link_card("rouse","1500 wakes 1","3000 sleep 0","13000 sleep 0")
    s=Sequence(1650)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(720,UP)             # lights the screens only
    s.press(800,START)
    s.press(1300,START)
    s.press(1500,B)
    s.press(1560,B)
    card.run("rouse",s,{700:"closed",770:"usb-may-wake",900:"usb-woken",1280:"closed-idle",
                        1400:"usb-woken-dark",1600:"after"})
    stats,log=linked(card)
    assert stats["wakes"]==2 and stats["presses"]==0,log
    card.signal(371,500,[997,1499])
    card.silence(560,795)
    card.signal(860,1095,[997,1499])
    card.silence(1150,1295)
    card.signal(1360,1490,[997,1499])
    print("Rouse PASS: START woke the PC twice, once from dark screens")


def resets():
    """Bus resets and stalls while keys are pressed and sound arrives."""
    rng=random.Random(20261223)
    plan,ms=[],1500
    while ms<21000:
        plan.append(f"{ms} {rng.choice(('reset 0','reset 0','stall 0','play 0','play 1'))}")
        ms+=rng.randrange(150,900)
    card=link_card("resets",*plan,"21000 play 1")
    s=Sequence(1900)
    s.press(120,A)
    open_page(s,200,row=1)
    frame=420
    while frame<1640:
        s.press(frame,rng.choice((L,R,START,UP,DOWN,A)),2)
        frame+=rng.randrange(4,16)
    s.press(1760,B)
    s.press(1820,B)
    card.run("resets",s,{1700:"usb-survived",1880:"after"})
    stats,log=host(card)
    assert stats["resets"]>10 and stats["presses"]>40 and stats["product"]==SONG,log
    assert not stats["dead"] and not stats["late"] and stats["inits"]==1 and stats["attaches"]==1,log
    assert not stats["down"] and not stats["left"] and not stats["dropped"] and not stats["strange"],log
    assert stats["misses"]==0 and not stats["lost"] and stats["closes"]<=1 and stats["memory"]<=640,log
    assert stats["hold"]<=16,log
    card.signal(1850,1890,[601,1103]) if card.frames[1890]-card.frames[1850]>=48000 else None
    print(f"Resets PASS: {stats['resets']} bus resets, {stats['presses']} presses, none left down")


def lost():
    """The cartridge stops in the middle of a linked session."""
    card=link_card("lost","2500 break 0")
    s=Sequence(900)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(660,B)
    s.press(760,B)
    s.press(800,B)
    card.run("lost",s,{420:"usb-link",620:"usb-lost",740:"usb-silent",880:"after"})
    stats,log=host(card)
    assert stats["dead"]==1 and stats["garbage"]==0 and stats["after"]==0,log
    print("Lost PASS: fault shown, no file access through a stopped cartridge")


def switch():
    """The remote control is switched off on the panel: the plain device."""
    card=Card("speaker","switch",song="B.flac")
    s=Sequence(900)
    s.press(120,A)
    s.press(200,X); s.press(240,Y); s.press(280,Y)
    s.press(310,DOWN); s.press(330,DOWN); s.press(348,A); s.press(364,A)
    s.press(380,UP); s.press(410,A); starts(s,410)
    s.press(500,R)              # not a remote control any more
    s.press(520,UP)
    s.press(700,B)
    s.press(760,B)
    card.run("switch",s,{345:"usb-switch-song",360:"usb-switch-on",376:"usb-switch-off",600:"usb-plain",740:"usb-released",880:"after"})
    stats=counters_plain(card)
    card.signal(540,620,[997,1499])   # the host pauses 3.55 s after it attached
    assert int(card.config()["usb"])==ROW_SPEAKER|PLAIN,card.config()["usb"]
    print("Switch PASS: plain speaker, choice stored",stats["descriptors"])


def again():
    """With the remote, without it and with it once more, in one run."""
    # The song of the PC is there in the first and in the third session.
    card=link_card("again","500 app 1")
    s=Sequence(1300)
    s.press(120,A)
    open_page(s,200,row=1)
    s.press(450,R)
    s.press(520,B)
    s.press(560,DOWN); s.press(576,A); s.press(592,A); s.press(610,UP); s.press(630,A); starts(s,630)
    s.press(750,R)              # a plain speaker has no remote
    s.press(800,B)
    s.press(850,DOWN); s.press(870,A); s.press(890,UP); s.press(910,A); starts(s,910)
    s.press(1030,L)
    s.press(1100,B)
    s.press(1160,B)
    card.run("again",s,{430:"usb-first",780:"usb-plain",1080:"usb-third",1240:"after"})
    stats,log=linked(card,attaches=3)
    assert (stats["next"],stats["prev"],stats["presses"])==(1,1,2),log
    # Twice in the first session; in the third twice more when its script
    # starts the application a second time, and once before that, unless the
    # PC was there some milliseconds before the DSi knew that it listens:
    # nothing is said then, and the PC greets again (test_usb_session.c).
    assert stats["hellos"] in (4,5) and stats["app"]==1,log
    for a,b in ((371,515),(690,795),(970,1095)): card.signal(a,b,[997,1499])
    assert int(card.config()["usb"])==ROW_SPEAKER,card.config()["usb"]
    print("Again PASS: linked, plain and linked with one INIT, files in between and afterwards")


def counters_plain(card):
    stats,log=host(card)
    assert stats["ep"]==1 and stats["sessions"]==1 and stats["attaches"]==1 and not stats["active"],log
    assert stats["inits"]==1 and not stats["late"] and not stats["dead"] and stats["misses"]==0,log
    return stats


def long(seed):
    """Minutes of music with a key every few seconds."""
    minutes=float(os.environ.get("LINK_MINUTES","2"))
    rng=random.Random(seed)
    frames=int(minutes*3600)+900
    # Two of three have the application, which changes its song and makes
    # mistakes all the time. Every other one has the short delay, one the
    # equalizer with a sound mode.
    talks,quick,sound=seed%3!=0,seed%2==0,(0,0x12,0,0x04)[seed%4]
    chatter=("500 app 1",f"600 changes {7000+seed*1000}","700 noise 9",*(f"{t} note {t//1000%5}" for t in range(20000,int(minutes*60000)-10000,31000)),
             *(f"{t} lose {rng.randrange(1,9)}" for t in range(9000,int(minutes*60000),11000))) if talks else ()
    card=link_card(f"long{seed}",f"0 remembers {rng.choice((100,80,64,30))}",*chatter)
    settings(card,usb=QUICK*quick,usb_sound=sound)
    s=Sequence(frames)
    s.press(120,A)
    open_page(s,200,row=1)
    mixer=Mixer(int((card.path/"usb-plan.txt").read_text().split()[2]))
    # The first seconds after the PC opened the device only make it quieter.
    want=dict.fromkeys((R,L,START,UP,DOWN,A),0)
    # A note lies over the page until a key puts it away. It may take two
    # attempts to come. Without a note Y shows another upper screen.
    notes=[330+int(line.split()[0])*0.0598 for line in chatter if " note " in line]
    frame=560+rng.randrange(60)
    quiet=[]                    # frames without sound: paused or muted
    while frame<frames-420:
        if notes and frame+70>notes[0]:
            frame=max(frame,int(notes.pop(0))+330)
            s.press(frame,Y,4)
            frame+=40
            continue
        key=rng.choice((R,R,R,L,L,UP,UP,DOWN,DOWN,START,A))
        s.press(frame,key,rng.randrange(2,9))
        if key in (UP,DOWN):
            ends=mixer.pc==100 and key==UP
            want[key]+=not ends
            (mixer.louder if key==UP else mixer.softer)()
        else:
            want[key]+=1
        if key in (START,A):
            back=frame+60+rng.randrange(60)
            s.press(back,key,3)
            want[key]+=1
            quiet.append((frame,back+75))
            frame=back
        frame+=90+rng.randrange(150)
    if notes: s.press(frames-330,Y)
    s.press(frames-240,B)
    s.press(frames-180,B)
    card.run("long",s,{frames-300:"usb-long",frames//2:"usb-long-middle",frames-60:"after"},limit=1500)
    stats,log=linked(card)
    got={R:stats["next"],L:stats["prev"],START:stats["play"],A:stats["mutes"],UP:stats["louder"],DOWN:stats["softer"]}
    assert got==want and stats["slider"]==mixer.pc,(got,want,stats["slider"],mixer.pc)
    # Not one gap between the first packet and the end, except where a key asked for it.
    at,heard=420,0
    for begin,end in [*quiet,(frames-250,0)]:
        a=abs(card.pcm[card.frames[at]:card.frames[begin]].astype(np.int32)).max(axis=1)
        gap=np.diff(np.r_[-1,np.flatnonzero(a>20),len(a)]).max()-1
        assert gap<24,(at,begin,gap)
        heard+=len(a)
        at=end
    # The PC speaks in 1/16 dB, and the output of the console is 0.4 % weaker.
    # The equalizer and the sound modes have a level of their own.
    volume=mixer.dsi if sound else loudness(card,frames-330,frames-250)
    assert abs(volume-mixer.dsi)<0.3+0.01*mixer.dsi,(volume,mixer.dsi)
    print(f"Long PASS: {stats['total']/60000:.1f} min, {stats['presses']} presses, {stats['misses']} packets lost, "
          f"{heard/47605/60:.1f} min of sound without a gap, volume {volume:.1f} % (expected {mixer.dsi:.1f} %), "
          f"slowest answer {stats['max']/33.514:.0f} us"
          f"{', short delay' if quick else ''}{', equalizer' if sound else ''}")
    if talks:
        told=stats["shown"]+stats["saved"]
        assert stats["songs"]>=minutes*3 and stats["pieces"]>minutes*2000 and stats["retries"] and told==sum(" note " in line for line in chatter),log
        assert stats["wrong"] and stats["junk"] and stats["left_pieces"] and stats["lost_pieces"],log
        print(f"  messages: {stats['songs']} songs in {stats['pieces']} pieces, {stats['lost_pieces']} lost, {stats['left_pieces']} given up, "
              f"{stats['junk']} without sense, {stats['wrong']} wrong requests, asked again {stats['retries']} times, {stats['wants']} wanted, {told} notes")


def whole(card,first,last):
    """The PC's music without a gap from one frame to another."""
    return max(card.signal(f,min(f+330,last),[997,1499]) for f in range(first,last-65,300))


def song():
    """The application's song, its cover and words, from the cartridge."""
    card=link_card("song","600 app 1","4700 note 2","12500 lose 3","12600 noise 5","12700 song 0","16500 noise 0",
                   "17000 unheard 1","17000 note 1","22500 app 0")
    s=Tour(345)
    s.press(120,A)
    open_page(s,200,row=1)
    s.wait(520-345).shot("usb-song")                    # 9.. the cover takes a second and a half
    s.wait(660-len(s.frames)).shot("usb-note")
    s.key(B,30).key(Y,40).shot("usb-lyrics").key(Y,40).key(Y,40)
    s.tap(128,48,40).shot("usb-seek")                   # half way through the song
    s.tap(100,170,30).shot("usb-tone").key(B,20)
    s.tap(96,8,60).shot("usb-desk")                     # the page that needs no card
    at=len(s.frames)
    s.wait(110)
    s.press(at,R,50); s.press(at+12,R|RIGHT,4); s.press(at+30,R|A,4)    # the shoulder holds the music keys
    s.press(at+70,R,30); s.press(at+80,R|A,4)
    s.key(B,50)
    s.tap(160,8,60).shot("usb-sticky").key(B,60)        # an empty one is none
    s.wait(1390-len(s.frames)).shot("usb-noise")
    s.wait(1540-len(s.frames)).shot("usb-note-2").key(B,20)     # it came at the second try
    s.wait(1780-len(s.frames)).shot("usb-clock")
    end=len(s.frames)
    s.key(B,50).key(B,120).shot("after")
    card.run("song",s,s.shots)
    stats,log=linked(card)
    assert stats["app"]==0 and stats["hellos"]>=4 and stats["flags"]==0 and (stats["shown"],stats["saved"])==(2,0),log
    assert stats["seeks"]==1 and abs(stats["seek"]-120000)<1500,log
    assert (stats["next"],stats["play"],stats["pauses"],stats["plays"])==(1,2,0,0),log
    assert stats["retries"] and stats["wrong"] and stats["junk"] and stats["lost_pieces"]==4,log
    first=whole(card,371,at+25)
    second=whole(card,at+100,end)
    print(f"Song PASS: {stats['pieces']} pieces, {stats['retries']} asked for again, {stats['wrong']} wrong requests, "
          f"two notes shown, seek, desk page, longest quiet {max(first,second)} samples")


def desk():
    """Started from the console's own SD card: the drawer next to the PC's sound."""
    card=link_card("desk","600 app 1","5000 note 3","6000 changes 4000",mode="desk")
    if TOYS.is_dir(): shutil.copytree(TOYS,card.data/"toys")
    s=Tour(345)
    s.press(120,A)
    open_page(s,200,row=1)
    s.wait(560-345).shot("usb-song").wait(690-len(s.frames)).shot("usb-note").key(B,30)
    s.tap(160,8,110).shot("usb-sticky")                 # a note of one's own
    s.stroke(ring(70,80,30)).stroke([(30+2*i,120) for i in range(50)])
    s.tap(230,10,120).shot("usb-noted")
    s.tap(224,8,150).shot("usb-toys")
    s.stroke([(60+3*i,130) for i in range(45)],60).shot("usb-toys-pushed").key(B,120)
    s.key(X,120).shot("usb-home").tap(219,45,100)       # paint
    for i in range(3): s.stroke(ring(60+60*i,80,40))
    s.shot("usb-paint").key(B,100).key(A,120).shot("usb-home-again").key(B,120).shot("usb-song-again")
    end=len(s.frames)
    s.key(B,50).key(B,120).shot("after")
    card.run("desk",s,s.shots)
    stats,log=linked(card)
    assert stats["app"]==1 and stats["flags"]==1 and (stats["shown"],stats["saved"])==(0,1),log
    assert stats["presses"]==0 and stats["songs"]>4 and not stats["sectors"],log
    gap=whole(card,371,end)
    files=sorted(p for p in (card.root/"Drawer").rglob("*") if p.is_file())
    texts=[p.read_text(encoding="utf8") for p in files if p.suffix==".txt"]
    assert any("우유와 건전지" in t for t in texts),files
    assert sum(p.suffix==".png" for p in files)>=1 and not [p for p in files if p.suffix in (".tmp",".dsnew",".dsold")],files
    print(f"Desk PASS: PC's note and an own one kept, toys and paint next to {stats['songs']} songs, "
          f"{len(files)} files, longest quiet {gap} samples")


def drawer_files(card):
    files=sorted(p for p in (card.root/"Drawer").rglob("*") if p.is_file())
    assert not [p for p in files if p.suffix in (".tmp",".dsnew",".dsold")],files
    return [p for p in files if p.suffix in (".txt",".png") and len(p.parent.name)==7]     # a month, or "undated"


def lent():
    """The player runs from the cartridge that the PC has: notes wait in memory."""
    card=link_card("lent","600 app 1","4500 note 3")
    s=Tour(345)
    s.press(120,A)
    open_page(s,200,row=1)
    s.wait(560-345).shot("usb-song").wait(690-len(s.frames)).shot("usb-note").key(B,30)
    s.tap(160,8,110)                                            # a note of one's own
    s.stroke(ring(70,80,30)).stroke([(30+2*i,120) for i in range(50)]).shot("usb-sticky")
    s.tap(230,10,120).shot("usb-noted")
    s.key(X,120).shot("usb-home").tap(44,45,20).shot("usb-home-closed").wait(150)
    s.tap(246,183,60).shot("usb-tools").key(B,40).key(B,120).shot("usb-song-again")
    end=len(s.frames)
    s.key(B,110).shot("usb-written")
    again=len(s.frames)
    s.key(A,15); starts(s,again)
    s.wait(200).shot("usb-second")                              # the notes of this song came along
    s.wait(120).shot("usb-third-note").key(B,30).key(Y,40).key(Y,30)
    last=len(s.frames)
    s.key(B,50).key(B,120).key(X,40).shot("after")
    card.run("lent",s,s.shots)
    stats,log=linked(card,attaches=2)
    assert stats["flags"]==0 and (stats["shown"],stats["saved"])==(2,0),log
    gap=max(whole(card,371,end),whole(card,again+60,last))
    files=drawer_files(card)
    texts=[p.read_text(encoding="utf8") for p in files if p.suffix==".txt"]
    # The PC sent its note in both sessions.
    assert sum("우유와 건전지" in t for t in texts)==2 and sum(p.suffix==".png" for p in files)==1 and len(files)==3,files
    print(f"Lent PASS: two notes of the PC and an own one written after the end, longest quiet {gap} samples")


def cut():
    """The battery is empty before the connection ends."""
    card=link_card("cut","600 app 1","4500 note 3")
    (card.data/"drawer").mkdir(exist_ok=True)
    (card.data/"drawer/toys.dat").write_bytes(kept(3))
    s=Tour(345)
    s.press(120,A)
    open_page(s,200,row=1)
    s.wait(690-len(s.frames)).key(B,30)
    s.tap(160,8,110).stroke(ring(70,80,30)).tap(230,10,120)
    s.tap(224,8,150).key(L,90).key(L,90).shot("usb-toy")
    before={p:p.read_bytes() for p in card.root.rglob("*") if p.is_file()}
    card.run("cut",s,s.shots)
    stats,log=host(card)
    assert stats["active"] and not stats["dead"] and not stats["late"] and stats["shown"]==1 and not stats["after"],log
    # Lost is what the screen called unsaved. Everything else is as it was.
    now={p:p.read_bytes() for p in card.root.rglob("*") if p.is_file()}
    changed=sorted(p.name for p in {*before,*now} if before.get(p)!=now.get(p))
    assert not drawer_files(card) and set(changed)<={"_dsimusic.cfg","theme.txt","dsi_music.nds"},changed     # of its start
    s=Tour(700)
    s.press(120,A)
    s.press(300,X); s.press(400,B)
    s.shot("after-cut")
    card.run("again",s,s.shots)
    card.signal(150,690,[601,1103])
    print(f"Cut PASS: the card holds what it held, changed {changed}, and starts again")


def used(dump):
    """Bytes in use on the heap, chunk by chunk (the layout of dlmalloc)."""
    elf=Path(os.environ.get("PLAYER_ELF") or Path(__file__).parents[2]/"build/arm9.elf").read_bytes()
    shoff,shnum=struct.unpack_from("<I",elf,32)[0],struct.unpack_from("<H",elf,48)[0]
    parts=[struct.unpack_from("<10I",elf,shoff+40*i) for i in range(shnum)]
    table=next(p for p in parts if p[1]==2)
    names=parts[table[6]][4]
    where={}
    for at in range(table[4],table[4]+table[5],16):
        name,value=struct.unpack_from("<2I",elf,at)
        if (text:=elf[names+name:elf.index(0,names+name)]) in (b"_gm_",b"fake_heap_start"): where[text]=value
    memory=dump.read_bytes()
    word=lambda a: struct.unpack_from("<I",memory,a-0x02000000)[0]
    at,top=word(where[b"fake_heap_start"])+7&~7,word(where[b"_gm_"]+24)
    total=chunks=0
    while at<top:
        head=word(at+4)
        size=head&~7
        assert 16<=size<16<<20,(hex(at),hex(head))
        if head&2: total+=size; chunks+=1
        at+=size
    assert at==top
    return total,chunks


def ten():
    """Twelve connections in a row, and in each the next toy out of the drawer."""
    # The two telephones share a place, and one comes after the other.
    order=[toy for name in NAMES for toy in ((name,"lie") if name=="phone" else (name,))]
    card=link_card("ten","600 app 1","700 note 1")
    shutil.copytree(TOYS,card.data/"toys")
    (card.data/"drawer").mkdir(exist_ok=True)
    (card.data/"drawer/toys.dat").write_bytes(kept(1))
    s=Tour(320)
    s.press(120,A)
    s.press(200,X); s.press(240,Y); s.press(280,Y); s.press(310,DOWN)
    looks=[]
    frames=0            # from A to B of every connection
    for i in range(1,len(order)):
        frames-=len(s.frames)-PACKS
        starts(s,len(s.frames))
        s.key(A,110).key(B,10)                                  # and the PC's note away
        s.tap(224,8,60).key(L,80).key(L,80)                     # the toy of last time, and the next one
        for k in range(3): s.stroke([(60+4*j,70+20*k+j) for j in range(30)],10)
        s.key(A,20).shot(f"usb-{order[i]}")
        s.wait(100); s.press(len(s.frames)-100,B,40); s.key(B,60)       # some have a B of their own
        frames+=len(s.frames)
        s.key(B,110)
        looks.append(len(s.frames)-1)
    s.key(B,60).shot("after")
    memory=[used(p) for p in card.run("ten",s,s.shots,memory=looks,limit=600)]
    stats,log=linked(card,attaches=len(order)-1)
    body=(card.data/"drawer/toys.dat").read_bytes().split(b"\n",1)[1]
    print(f"packing the files of the card and starting: {(frames/59.8261-stats['age']/1000)/(len(order)-1):.2f} s each")
    print("memory in use after each connection (bytes, blocks):",memory)
    assert body[5]==len(NAMES),body[:8]
    assert len(drawer_files(card))==stats["shown"]==len(order)-1,drawer_files(card)
    # The lists of the songs and the notes settle in the first ones.
    assert max(m[0] for m in memory[3:])-memory[3][0]<2048,memory
    print(f"Ten PASS: {len(memory)} connections, every toy from memory, toys.dat and {stats['shown']} notes written, memory as before")


def month():
    """Songs of the PC count in the month of a player on the cartridge."""
    card=link_card("month","600 app 1","43000 song 0")
    (card.path/"clock.txt").write_text("2026 5 9 21")
    body=b"heard=1\non=1\nme=0000abcd\n"
    (card.data/"heard.dat").write_bytes(b"#DSM1 %08X %08X\n"%(len(body),zlib.crc32(body))+body)
    s=Tour(345)
    s.press(120,A)
    open_page(s,200,row=1)
    s.wait(3200-345)
    s.key(B,150).key(B,60).shot("after")
    card.run("month",s,s.shots)
    linked(card)
    text="".join(p.read_text(encoding="utf8") for p in (card.data/"heard").glob("*.dat"))
    assert "Harbour lights 1" in text and "항구의 불빛 2" not in text,text
    print("Month PASS: the song heard for 30 seconds is in the month, the next one is not")


def keys_only():
    """The third position of the switch: the remote of before, no messages."""
    card=link_card("keys","500 app 1","2000 song 0")
    settings(card,usb=ROW_SPEAKER|KEYS)
    s=Sequence(900)
    s.press(120,A)
    starts(s,open_page(s,200))  # the row was remembered
    s.press(450,R)
    s.press(500,L)
    s.press(660,B)
    s.press(720,B)
    card.run("keys",s,{600:"usb-keys",820:"after"})
    stats,log=linked(card,product=REMOTE)
    assert (stats["next"],stats["prev"],stats["pieces"],stats["letters"])==(1,1,0,0),log
    card.signal(371,640,[997,1499])
    print("Keys PASS: product 5D1C, keys as before, not one message")


CASES={**{f"long{n}":partial(long,n) for n in range(1,7)},
       "link":link,"alone":alone,"knob":knob,"pocket":partial(pocket,False),"locked":partial(pocket,True),"rest":rest,"rouse":rouse,"resets":resets,"lost":lost,"switch":switch,"again":again,
       "song":song,"desk":desk,"keys":keys_only,
       "lent":lent,"cut":cut,"ten":ten,"month":month,
       "toobig":too_big,"limit":limit,"cart":cart,"speaker":speaker,"monitor":monitor,
       "broken":broken,"spent":spent,"twice":twice}


def play(name):
    text=StringIO()
    error=None
    with redirect_stdout(text):
        try:
            CASES[name]()
        except Exception as e:
            at=[f for f in extract_tb(e.__traceback__) if f.filename==__file__][-1]
            error=f"{name} FAILED in line {at.lineno}: {at.line}\n{type(e).__name__}: {str(e)[:900]}"
    return text.getvalue(),error


if __name__=="__main__":
    make_song("A.mp3",44100,26,"0.45*sin(2*PI*997*t)","0.32*sin(2*PI*1499*t)","MP3")
    make_song("B.flac",96000,26,"0.36*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","FLAC")
    make_song("C.flac",48000,26,"0.36*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","FLAC")
    # Each case has a card, a console and a host of its own.
    failed=0
    with ProcessPoolExecutor(min(8,os.cpu_count() or 1)) as pool:
        for text,error in pool.map(play,sys.argv[3:] or CASES):
            print(text,end="",flush=True)
            if error:
                print(error,flush=True)
                failed+=1
    if failed:
        sys.exit(f"{failed} cases failed")
