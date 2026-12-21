"""Drive the USB ROM with synthetic Slot-1 and USB host events.

The two stereo probes use different measurement points: the console SPU
output and the packets actually returned to the simulated host. The host
releases the interface at 3.55 s and takes it again at 4.3 s.
"""
from test_rom import A, R, X, Y, DOWN, RIGHT, UP, Card, Sequence, np, make_song


def counters(card, ep):
    log=(card.path/"usb-host.txt").read_text()
    (card.out/"usb-host.txt").write_text(log)
    stats={k:int(v) for k,v in (item.split("=") for item in log.splitlines()[-1].split())}
    print(card.mode, stats)
    assert bool(stats["sectors"])==(card.mode=="cache")
    assert stats["descriptors"]==2 and stats["ep"]==ep and stats["age"]>6000
    assert stats["misses"]==0 and stats["transfers"]==stats["age"]-790,log[:780]
    if ep==1: # Stop may fall between the final USB event and its Slot-1 DMA.
        assert 0<=stats['transfers']-stats['reads']<=1
    else:
        assert stats['reads']==0
    assert (card.path/"usb.s16").stat().st_size==stats["transfers"]*192


def speaker():
    card=Card("speaker","no-media")
    s=Sequence(675)
    s.press(35,A|Y,27)
    s.press(355,A)
    s.press(402,A)
    s.press(415,UP)
    s.lid(525,65)
    card.run("speaker",s,{31:"usb-boot",47:"usb-hold",164:"usb-speaker",
                           283:"usb-host-paused",380:"usb-muted",465:"usb-volume"})
    counters(card,1)
    card.signal(86,226,[997,1499])
    card.silence(274,297)
    card.silence(371,397)
    card.signal(436,663,[997,1499])
    def peak(first,last):
        return np.abs(card.pcm[card.frames[first]:card.frames[last]].astype(int)).max(axis=0)
    ratio=peak(436,663)/peak(86,226)
    assert np.all(abs(ratio-1.2)<0.03),ratio
    print("Speaker PASS: no storage, stereo, alt 0/1, mute, volume and lid")


def monitor():
    card=Card("monitor","music")
    s=Sequence(1210)
    s.touch(35,125,51,26)
    s.press(153,A,6)
    s.press(539,R,6)
    card.run("monitor",s,{31:"usb-menu",100:"mp3",220:"stream",680:"flac"})
    counters(card,129)
    # SPU keeps running independently of the host closing its stream.
    card.signal(196,510,[997,1499])
    card.signal(640,1180,[601,1103])
    usb_tones(card,[(2100,3330,[997,1499]),(3900,6480,[997,1499]),(9500,17400,[601,1103])])
    # A one-second synthetic fixture from the ROM, for the Windows pump test.
    with (card.path / "usb.s16").open("rb") as f:
        f.seek(2200 * 192)
        sample = f.read(48000 * 4)
        assert len(sample) == 48000 * 4
        (card.out / "test-stereo.s16").write_bytes(sample)
    print("Monitor PASS: touch, internal SD, SPU, stereo MP3 and FLAC on USB")


def usb_tones(card,intervals):
    pcm=np.fromfile(card.path/"usb.s16","<i2").reshape(-1,2).astype(np.int32)
    for start,end,freq in intervals:
        a=pcm[start*48:end*48]
        n=len(a)
        measured=abs(np.fft.rfft(a*np.hanning(n)[:,None],axis=0)).argmax(axis=0)*(48000/n)
        gap=np.diff(np.r_[-1,np.flatnonzero(abs(a).max(axis=1)>100),n]).max()-1
        print(f"USB {start}..{end} ms: {measured.round(2)} Hz, longest quiet interval {gap} samples")
        assert np.max(abs(measured-freq))<1 and 1000<abs(a).max()<30000 and gap<24


def cache():
    card=Card("cache","cart")
    songs=card.root/"music"
    songs.mkdir()
    (card.root/"A.mp3").rename(songs/"A.mp3")
    with (songs/"0.mp3").open("wb") as f:
        f.truncate(10*1024*1024+1)
    s=Sequence(900)
    s.press(35,A|R,26)
    s.press(89,A)
    s.press(117,DOWN)
    s.press(141,A)
    s.press(245,A)
    s.press(463,RIGHT)
    s.press(523,X)
    s.press(577,A)
    s.press(645,A)
    card.run("cache",s,{31:"usb-menu",77:"usb-pick",105:"usb-too-big",180:"usb-buffer",
                        282:"usb-play",558:"usb-seek",751:"usb-resumed"})
    counters(card,129)
    card.silence(194,239)
    card.signal(285,445,[997,1499])
    card.silence(598,642)
    card.signal(672,897,[997,1499])
    usb_tones(card,[(2180,3300,[997,1499]),(8500,10990,[997,1499])])
    print("Cart PASS: reject oversize, RAM playback, seek, pause, resume, storage exclusion")


def full_cache():
    card=Card("cache","limit")
    # A valid FLAC padded to the exact maximum. No internal SD device.
    with (card.root/"B.flac").open("ab") as f:
        assert f.tell()<10*1024*1024
        f.truncate(10*1024*1024)
    s=Sequence(1120)
    s.touch(35,127,115,26)
    s.press(94,DOWN)
    s.press(116,A)
    s.press(565,A)
    card.run("limit",s,{88:"usb-root",462:"usb-full",724:"usb-flac"})
    counters(card,129)
    card.signal(637,1090,[601,1103])
    print("Cart PASS: 10 MiB stereo FLAC at 96 kHz")


if __name__=="__main__":
    make_song("A.mp3",44100,26,"0.45*sin(2*PI*997*t)","0.32*sin(2*PI*1499*t)","MP3")
    make_song("B.flac",96000,26,"0.36*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","FLAC")
    full_cache()
    cache()
    speaker()
    monitor()
