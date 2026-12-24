using System.Buffers.Binary;
using System.Diagnostics;
using System.Runtime.InteropServices;
using DSiMusic;
using DsiMusic.Desktop;

internal static partial class Tests
{
    // Through Windows itself, with a player of this test that makes no sound. The
    // watcher may look at this one only, never at what the user is playing.
    private static void PretendedSession()
    {
        Check(Until(() => Com.Held == 0), "nothing is held before");
        int class_ = 0;
        try { using var no = Com.Factory("Windows.Media.Control.NoSuchClass", new("2050c4ee-11a0-57de-aed7-c97c70338245")); }
        catch (COMException e) { class_ = e.HResult; }
        Check(class_ == unchecked((int)0x80040154), "a Windows without the class says so");
        if (!PcPlayers.Supported) { Check(PcPlayers.Open() == null, "nothing on an old Windows"); Console.WriteLine("  session: skipped, this Windows is older than 1809"); return; }
        string me = Path.GetFileName(Environment.ProcessPath)!;
        // Nobody plays: quiet, and nothing is left behind.
        using (var nobody = new WindowsPlayers("no such player"))
        {
            Thread.Sleep(700);
            nobody.Do(new(ReplyKind.Next));
            Thread.Sleep(300);
            Check(nobody.Now == null, "no player");
            nobody.Dispose();
            Check(nobody.Gone(2000) && Com.Held == 0, $"nothing is left of no player ({Com.Held})");
        }
        using var players = new WindowsPlayers(me);
        using (var player = new SessionPlayer())
        {
            player.Status(SessionPlayer.Playing);
            player.Song("Pretended Song", Png(200, 200, (_, _) => 0xff00ff00));
            player.Time(30, 200);
            if (!Until(() => players.Now != null, 6000)) { Console.WriteLine("  session: skipped, Windows shows no session for this process here"); return; }
            Check(Until(() => players.Now is { Song: { Title: "Pretended Song", Picture: not null } }), "title and picture");
            var now = players.Now!;
            Check(now is { Status: SongStatus.Playing, Song: { Artist: "Pretended Artist", Album: "Pretended Album" }, Rate: 1 } && now.Song.App == me, "what the player says");
            Check(Until(() => players.Now is { Length: 200000, Position: 30000 }), "the place");
            Check(players.Now!.Age is >= 0 and < 5000, $"when it was told ({players.Now!.Age:0} ms ago)");
            Check((players.Now!.Can & (SongCan.Next | SongCan.Pause | SongCan.Previous)) == (SongCan.Next | SongCan.Pause), "the controls");
            Check(SongCover.Make(SongCover.Decode(players.Now!.Song.Picture!)) is { } made && made.All(v => v == (0x8000 | 31 << 5)), "the picture");
            var time = Stopwatch.StartNew();
            player.Status(SessionPlayer.Paused);
            Check(Until(() => players.Now?.Status == SongStatus.Paused), "a pause");
            Check(time.ElapsedMilliseconds < 1500, "a pause is seen soon");
            // The buttons only for a player with a window of its own or a sound that runs; the place always.
            foreach (var (kind, name) in new[] { (ReplyKind.Next, "Next"), (ReplyKind.Play, "Play"), (ReplyKind.Seek, "Seek 90000") })
            {
                time.Restart();
                players.Do(new(kind, 90000));
                bool came = Until(() => player.Wishes.Contains(name), 1500);
                Console.WriteLine($"  session: {name} {(came ? $"arrived after {time.ElapsedMilliseconds} ms" : "did not arrive")} at the pretended player");
            }
            Check(player.Wishes.Contains("Seek 90000"), "wishes arrive at the player");
            // The title first, the picture later, then the same picture with every look.
            player.Song("Pretended Song 2", null);
            player.Status(SessionPlayer.Playing);
            Check(Until(() => players.Now?.Song is { Title: "Pretended Song 2", Picture: null }), "the next song, without the old picture");
            byte[] red = Png(64, 64, (_, _) => 0xffff0000);
            player.Song("Pretended Song 2", red);
            Check(Until(() => players.Now?.Song.Picture is { } p && p.AsSpan().SequenceEqual(red)), "a picture that comes late");
            var same = players.Now!.Song.Picture;
            Thread.Sleep(1200);
            Check(ReferenceEquals(same, players.Now!.Song.Picture), "the same picture is read once");
            Console.WriteLine("  session: title, picture, place and pause through Windows");
            player.Enabled(false);
            Check(Until(() => players.Now == null, 8000), "the player is gone");
        }
        players.Dispose();
        Check(players.Gone(4000) && players.Now == null && Com.Held == 0, $"every reference is given back ({Com.Held} are left)");
    }

    // Files made here: a second of nothing as WAV, and silent MP3 frames.
    private static void Lengths()
    {
        string root = Directory.CreateTempSubdirectory("DSiMusic-lengths-").FullName;
        try
        {
            var wav = new byte[44 + 88200];
            "RIFF"u8.CopyTo(wav); "WAVEfmt "u8.CopyTo(wav.AsSpan(8)); "data"u8.CopyTo(wav.AsSpan(36));
            foreach (var (at, value) in new[] { (4, wav.Length - 8), (16, 16), (20, 1 | 1 << 16), (24, 44100), (28, 88200), (32, 2 | 16 << 16), (40, 88200) })
                BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(at), value);
            string sound = Path.Combine(root, "one second.wav");
            File.WriteAllBytes(sound, wav);
            uint ms = PcPlayers.LengthOf(sound);
            Check(ms is >= 990 and <= 1010, $"a second ({ms} ms)");
            var mp3 = new byte[400 * 417];
            for (int i = 0; i < 400; i++) new byte[] { 0xff, 0xfb, 0x90, 0x00 }.CopyTo(mp3, i * 417);
            sound = Path.Combine(root, "침묵.mp3");
            File.WriteAllBytes(sound, mp3);
            ms = PcPlayers.LengthOf(sound);
            Check(ms is > 10000 and < 10900, $"400 frames ({ms} ms)");
            File.WriteAllText(Path.Combine(root, "x.mp3"), "no sound");
            Check(PcPlayers.LengthOf(Path.Combine(root, "x.mp3")) == 0 && PcPlayers.LengthOf(Path.Combine(root, "none.mp3")) == 0 && PcPlayers.LengthOf("") == 0, "files without a length");
            Check(Com.Held == 0, "nothing is held");
        }
        finally { Directory.Delete(root, true); }
    }
}
