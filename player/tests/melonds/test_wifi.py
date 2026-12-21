"""Boot the actual wireless ROM without APs, private firmware or real keys."""
import hashlib
from test_rom import A, B, X, Y, START, Card, Sequence, make_song, check_menu, Image, np


def lower(card,name):
    return np.asarray(Image.open(card.out / (name+".png")))[192:]


def run(mode):
    card=Card(mode,"wifi",song="B.flac")
    bad=card.data / "wifi" / "pairing.dat"
    bad.parent.mkdir()
    bad.write_bytes(b"incomplete pairing")
    seq=Sequence(700)
    for f,key in [(120,A),(212,X),(262,Y),(315,A),(400,B),(460,X),(584,Y),(668,B)]:
        seq.press(f,key)
    seq.touch(507,145,12)
    # The virtual SD and generic Slot-1 driver have no DSpico signature.
    # Press Y and repeatedly touch where a USB soft key would have been.
    for f in (615, 627, 639):
        seq.touch(f,122,174)
    seq.touch(563,108,83,18)
    card.run("connection",seq,{185:"player",244:"menu",291:"panel",367:"missing",
                               436:"back",548:"touch",610:"no-usb",652:"wifi-again",693:"return"},
             capture=range(550,653))
    check_menu("crystal",lower(card,"menu")>>3)
    card.signal(168,660,[601,1103])
    assert np.array_equal(lower(card,"panel"),lower(card,"touch"))
    assert np.array_equal(lower(card,"panel"),lower(card,"no-usb"))
    reference=(card.path/"shot-548.raw").read_bytes()[256*192*4:]
    assert len(reference)==256*192*4
    for f in range(550,653):
        raw=(card.path/f"shot-{f}.raw").read_bytes()[256*192*4:]
        assert raw==reference,(mode,"bottom panel changed under stationary touch or Y",f)
    assert np.array_equal(lower(card,"panel"),lower(card,"wifi-again"))
    assert np.count_nonzero(lower(card,"panel")!=lower(card,"missing"))>1500
    assert np.count_nonzero(lower(card,"back")!=lower(card,"missing"))>12000
    assert np.count_nonzero(lower(card,"return")!=lower(card,"panel"))>12000
    assert bad.read_bytes()==b"incomplete pairing" and not (bad.parent/"random.dat").exists()
    print(mode,"PASS Wi-Fi menu + A/B, USB hidden, 103 stable touch frames, corrupt pairing refused, FLAC stereo continuity")


def english():
    card=Card("slot","wifi-en",song="B.flac")
    seq=Sequence(680)
    for n,key in enumerate((START,X,X,A,START)):
        seq.press(100+n*30,key)
    for f,key in [(275,X),(323,Y),(387,A),(435,B),(481,X),(540,Y),(590,B)]:
        seq.press(f,key)
    card.run("english",seq,{300:"menu",360:"panel",420:"missing",565:"again",634:"back"})
    assert np.array_equal(lower(card,"panel"),lower(card,"again"))
    assert np.count_nonzero(lower(card,"panel")!=lower(card,"missing"))>1500
    assert np.count_nonzero(lower(card,"panel")!=lower(card,"back"))>12000
    assert not (card.data/"wifi").exists()
    print("slot PASS English shortcut, missing registration and repeated open")


def no_profile():
    # This passes the on-disk checksum only. There is no AP in generated firmware,
    # so TLS must never be reached and the entropy seed must remain untouched.
    card=Card("slot","offline",song="B.flac")
    data=card.data/"wifi"
    data.mkdir()
    body=b"DMW1"+bytes(range(32))+b"synthetic fixture"
    (data/"pairing.dat").write_bytes(body+hashlib.sha256(body).digest())
    (data/"random.dat").write_bytes(bytes(range(32)))
    seq=Sequence(1510)
    for f,key in [(120,X),(166,Y),(218,A),(1210,B),(1345,X)]:
        seq.press(f,key)
    card.run("offline",seq,{144:"menu",200:"panel",270:"start",730:"offline",1155:"timeout",1300:"back",1420:"menu-again"})
    assert (data/"random.dat").read_bytes()==bytes(range(32))
    assert np.count_nonzero(lower(card,"panel")!=lower(card,"offline"))>1500
    assert np.count_nonzero(lower(card,"timeout")!=lower(card,"panel"))>1000
    assert np.array_equal(lower(card,"menu"),lower(card,"menu-again"))
    print("slot PASS generated firmware without WFC, cancel/offline and re-open menu")


if __name__=="__main__":
    make_song("B.flac",96000,14,"0.36*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","두 번째 FLAC")
    for device in ("sd","slot"):
        run(device)
    english()
    no_profile()
