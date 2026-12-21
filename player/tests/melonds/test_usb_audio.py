"""Drive USB sessions of the standard ROM on a synthetic DSpico and USB host.

Nothing happens at launch. Every session is started from the running player
with X, Y, Y (the USB page of the PC panel) and ended with B. The virtual
cartridge serves files before and after a session and fails the run on any
storage command in between.

The stereo probes use different measurement points: the console SPU output
and the packets actually returned to the simulated host. The host releases
the interface 3.55 s after it attached and takes it again at 4.3 s.
"""
import sys

from test_rom import A, B, R, X, Y, DOWN, RIGHT, UP, Card, Sequence, np, make_song


def open_page(s, frame, row=0):
    """X, Y, Y, then the row and A. Returns the frame of the A press."""
    s.press(frame, X)
    s.press(frame+40, Y)
    s.press(frame+80, Y)
    if row:
        s.press(frame+110, DOWN)
    s.press(frame+135, A)
    return frame+135


def host(card):
    log=(card.path/"usb-host.txt").read_text()
    (card.out/"usb-host.txt").write_text(log)
    stats={k:int(v) for k,v in (item.split("=") for item in log.splitlines()[-1].split())}
    print(card.path.name, stats)
    return stats,log


def counters(card, ep, *, attaches=1):
    stats,log=host(card)
    media=card.mode!="monitor"
    # Files are served before and after the session, never during it: the
    # cartridge ends the run on a storage command while USB is active.
    assert bool(stats["sectors"])==media and bool(stats["after"])==media
    assert stats["sessions"]==1 and stats["attaches"]==attaches and not stats["active"]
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
    card.signal(360,790,[997,1499])
    card.signal(830,1390,[601,1103])
    usb_tones(card,[(300,3300,[997,1499]),(4700,10600,[601,1103])])
    # A one-second synthetic fixture from the ROM, for the Windows pump test.
    with (card.path / "usb.s16").open("rb") as f:
        f.seek(1200 * 192)
        sample = f.read(48000 * 4)
        assert len(sample) == 48000 * 4
        (card.out / "test-stereo.s16").write_bytes(sample)
    print("Monitor PASS: X, Y, Y, re-attach after an abandoned enumeration, internal SD queue, "
          "stereo MP3 and FLAC on USB, release")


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
    card.signal(380,580,[997,1499])
    card.signal(623,691,[997,1499])
    card.silence(719,745)
    card.signal(775,892,[997,1499])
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
    print("Cart PASS: over 10 MiB refused without stopping music or claiming the slot")


def limit():
    card=Card("cache","limit",song="B.flac")
    with (card.root/"A.flac").open("ab") as f:
        assert f.tell()<10*1024*1024
        f.truncate(10*1024*1024)
    s=Sequence(1500)
    s.press(120,A)
    open_page(s,200)
    s.press(1380,B)
    card.run("limit",s,{345:"usb-buffer",600:"usb-load",1300:"usb-flac",1440:"usb-released"})
    counters(card,129)
    card.signal(160,561,[601,1103])
    card.signal(643,1310,[601,1103])
    usb_tones(card,[(300,3320,[601,1103]),(3910,11500,[601,1103])])
    print("Cart PASS: 10 MiB stereo FLAC at 96 kHz, release and storage recovery")


def speaker():
    card=Card("speaker","speaker",song="B.flac")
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


if __name__=="__main__":
    make_song("A.mp3",44100,26,"0.45*sin(2*PI*997*t)","0.32*sin(2*PI*1499*t)","MP3")
    make_song("B.flac",96000,26,"0.36*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","FLAC")
    cases={"toobig":too_big,"limit":limit,"cart":cart,"speaker":speaker,"monitor":monitor}
    for name in sys.argv[3:] or cases:
        cases[name]()
