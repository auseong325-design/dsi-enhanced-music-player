using System.Buffers.Binary;
using System.Text;
using DSiMusic;
using DsiMusic.Desktop;

internal static partial class Tests
{
    private static void PlaceByClock()
    {
        var c = new SongClock();
        void Is(double want, long now, string what) => Check(Math.Abs(c.At(now) - want) < 2, $"{what}: {c.At(now)}, not {want}");
        c.Read(true, true, 1, 10, 30000, 200000, 4000, 1000);
        Is(34000, 1000, "told 4 s ago");
        Is(44000, 11000, "goes on by the clock");
        c.Read(false, true, 1, 10, 30000, 200000, 14000, 11000);
        Is(44000, 11000, "the same report again changes nothing");
        // A pause that comes without a new place.
        c.Read(false, false, 1, 10, 30000, 200000, 20000, 17000);
        Is(50000, 17000, "stops where it was");
        Is(50000, 99000, "and stands still");
        c.Read(false, true, 1, 10, 30000, 200000, 90000, 100000);
        Is(51000, 101000, "goes on from there");
        c.Read(false, true, 1, 11, 90000, 200000, 0, 102000);
        Is(90000, 102000, "a jump");
        c.Read(false, true, 2, 12, 10000, 200000, 0, 103000);
        Is(12000, 104000, "twice as fast");
        // A new song while the player still tells the end of the last one.
        c.Read(true, true, 1, 12, 10000, 200000, 90000, 200000);
        Is(0, 200000, "a new song starts at its beginning");
        Check(c.Length == 0, "and its length is not known yet");
        c.Read(false, true, 1, 13, 0, 150000, 500, 201000);
        Is(500, 201000, "until the player tells it");
        Check(c.Length == 150000, "the length");
        // The place first, the title a moment later.
        c.Read(false, true, 1, 14, 0, 90000, 0, 300000);
        c.Read(true, true, 1, 14, 0, 90000, 400, 300400);
        Is(400, 300400, "a place told just before the title is that of the new song");
        Check(c.Length == 90000, "with its length");
        // Values that make no sense.
        c.Read(true, true, double.NaN, 0, double.NaN, -5, 1e18, 400000);
        Is(0, 400000, "nonsense");
        Check(c.Length == 0 && c.Rate == 1, "nonsense");
        c.Read(true, true, 1, 15, 5000, 60000, 3600_000, 500000);
        Is(5000, 500000, "an old report of a player that forgot to tell more");
        c.Read(false, true, 1, 16, 59000, 60000, 0, 500000);
        Is(60000, 590000, "not past the end");
        c.Read(true, true, 1, 17, 1e30, 1e30, 0, 600000);
        Is(0, 600000, "a broadcast without an end");
        // Runs back in time and hour-long gaps.
        var r = new Random(3);
        for (int i = 0; i < 20000; i++)
        {
            c.Read(r.Next(5) == 0, r.Next(2) == 0, r.NextDouble() * 20 - 5, r.Next(4), r.NextDouble() * 1e6 - 1e5, r.NextDouble() * 1e6 - 1e5, r.NextDouble() * 1e7 - 1e6, r.Next(1000000));
            double at = c.At(r.Next(1000000));
            Check(at >= 0 && (c.Length == 0 || at <= c.Length), "always inside the song");
        }
    }

    private static void Titles()
    {
        (string Title, string Clean)[] titles =
        [
            ("Blue Hour (Official Video)", "Blue Hour"), ("Blue Hour [Official Music Video]", "Blue Hour"), ("Blue Hour (Remastered 2011)", "Blue Hour"),
            ("Blue Hour - Remastered 2011", "Blue Hour"), ("Blue Hour - 2011 Remaster", "Blue Hour"), ("Blue Hour (2011 Remaster) [HD]", "Blue Hour"),
            ("Blue Hour (feat. Someone)", "Blue Hour"), ("Blue Hour ft. Someone", "Blue Hour"), ("Blue Hour (Lyric Video)", "Blue Hour"),
            ("Blue Hour Official Audio", "Blue Hour"), ("Blue Hour M/V", "Blue Hour"), ("[MV] Blue Hour", "Blue Hour"), ("Blue Hour | Official Video", "Blue Hour"),
            ("여름의 시작 (가사)", "여름의 시작"), ("여름의 시작 【공식 뮤직비디오】", "여름의 시작"), ("[M/V] 여름의 시작", "여름의 시작"),
            ("Blue Hour (Live)", "Blue Hour (Live)"), ("Blue Hour (Official Live Video)", "Blue Hour (Official Live Video)"), ("Blue Hour (Night Remix)", "Blue Hour (Night Remix)"),
            ("Blue Hour (Acoustic)", "Blue Hour (Acoustic)"), ("Video", "Video"), ("Official Video", "Official Video"), ("(Official Video)", "(Official Video)"), ("Lyrics", "Lyrics"), ("", ""),
            ("With You", "With You"), ("Featherweight", "Featherweight"), ("Audiophile (Part 2)", "Audiophile (Part 2)"), ("Stereo Hearts", "Stereo Hearts"),
        ];
        foreach (var (title, clean) in titles) Check(SongMatch.Clean(title) == clean, $"\"{title}\" became \"{SongMatch.Clean(title)}\"");
        Check(SongMatch.Person("Paper Lantern - Topic") == "Paper Lantern" && SongMatch.Person("PaperLanternVEVO") == "PaperLantern" && SongMatch.Person("Topic") == "Topic", "channels");

        // Same or not: title, artist, length and once more.
        (string A, string Aa, uint Al, string B, string Ba, uint Bl, int Rank)[] pairs =
        [
            ("Blue Hour (Official Video)", "Paper Lantern - Topic", 242000, "Blue Hour", "Paper Lantern", 241000, 3),
            ("Paper Lantern - Blue Hour (Official Video)", "Some Channel", 242000, "Blue Hour", "Paper Lantern", 242000, 3),
            ("Paper Lantern - Blue Hour (Official Video)", "Some Channel", 0, "Blue Hour", "Paper Lantern", 242000, 2),
            ("Blue Hour - Paper Lantern", "Paper Lantern", 0, "Blue Hour", "Paper Lantern", 0, 2),
            ("[MV] 파란 오후(Blue Afternoon) _ 여름의 시작(Summer) (Feat. 누구)", "큰 채널", 0, "여름의 시작", "파란 오후", 0, 2),
            ("[MV] 파란 오후(Blue Afternoon) _ 여름의 시작(Summer)", "큰 채널", 0, "Summer", "Blue Afternoon", 0, 2),
            ("파란 오후 '여름의 시작' MV", "큰 채널", 0, "여름의 시작", "파란 오후", 0, 2),
            ("Blue Hour", "Paper Lantern & Pixel Garden", 0, "Blue Hour", "Pixel Garden", 0, 2),
            ("BLUE  HOUR!", "paper lantern", 0, "Blue Hour", "Paper Lantern", 0, 2),
            ("Blue Hour", "Paper Lantern", 242000, "Blue Hour", "Paper Lantern", 300000, 0),
            ("Blue Hour (Live)", "Paper Lantern", 0, "Blue Hour", "Paper Lantern", 0, 0),
            ("Blue Hour", "Paper Lantern", 0, "Blue Hour (Night Remix)", "Paper Lantern", 0, 0),
            ("Blue Hour", "Somebody Else", 242000, "Blue Hour", "Paper Lantern", 242000, 0),
            ("Blue Hour", "", 242000, "Blue Hour", "Paper Lantern", 242000, 1),
            ("Blue Hour", "", 0, "Blue Hour", "Paper Lantern", 242000, 0),
            ("Night Drive", "Paper Lantern", 0, "Blue Hour", "Paper Lantern", 0, 0),
        ];
        foreach (var p in pairs)
        {
            int rank = SongMatch.Rank(SongMatch.Of(p.A, p.Aa), p.Al, SongMatch.Of(p.B, p.Ba), p.Bl);
            Check(rank == p.Rank, $"\"{p.A}\" / \"{p.B}\": {rank}, not {p.Rank}");
        }
        // Whatever a web page calls its title.
        var r = new Random(5);
        string signs = "()[]{}'\"“” -_|/&,.a가Ａ ft feat official video remaster 2011 \ud83c\u200b\t";
        for (int i = 0; i < 4000; i++)
        {
            var t = new StringBuilder();
            for (int n = r.Next(200); n > 0; n--) t.Append(signs[r.Next(signs.Length)]);
            SongMatch.Of(t.ToString(), t.ToString(0, t.Length / 2));
        }
        var time = System.Diagnostics.Stopwatch.StartNew();
        SongMatch.Of(new string('(', 100000) + new string(' ', 100000), new string('-', 100000));
        SongMatch.Of(string.Concat(Enumerable.Repeat("official ", 40)), string.Concat(Enumerable.Repeat(" x ", 100)));
        Check(time.ElapsedMilliseconds < 500, $"no title takes long ({time.ElapsedMilliseconds} ms)");
    }

    private static string Scratch() => Directory.CreateDirectory(Path.Combine(Path.GetTempPath(), "song-tests-" + Guid.NewGuid().ToString("N"))).FullName;

    private static void FindWords()
    {
        string root = Scratch(), lrc = Path.Combine(root, "lrc", "deep"), music = Path.Combine(root, "music");
        Directory.CreateDirectory(lrc);
        Directory.CreateDirectory(music);
        try
        {
            File.WriteAllText(Path.Combine(music, "02.lrc"), "[00:01.00]from the library\n[00:05.00]b\n");
            File.WriteAllText(Path.Combine(music, "03.lrc"), "[00:01.00]other length\n");
            File.WriteAllText(Path.Combine(lrc, "Pixel Garden - Starlit Arcade.lrc"), "[00:01.00]by its name\n");
            File.WriteAllBytes(Path.Combine(lrc, "x1.lrc"), Encoding.Unicode.GetPreamble().Concat(Encoding.Unicode.GetBytes("[ti:빗소리 정류장]\r\n[ar:모래시계]\r\n[length: 04:21]\r\n[00:02.00]by its tags\r\n")).ToArray());
            File.WriteAllText(Path.Combine(lrc, "long.lrc"), "[ti:Night Drive]\n[ar:Paper Lantern]\n[09:59.00]too long\n");
            File.WriteAllText(Path.Combine(lrc, "Paper Lantern - Plain.lrc"), "[ti:Plain]\n[ar:Paper Lantern]\nno times\nat all\n");
            File.WriteAllBytes(Path.Combine(lrc, "empty.lrc"), []);
            var noise = new byte[70000];
            new Random(1).NextBytes(noise);
            File.WriteAllBytes(Path.Combine(lrc, "noise.lrc"), noise);
            var library = new List<SongWords.Track>
            {
                new(Path.Combine(music, "02.mp3"), "Blue Hour", "Paper Lantern"), new(Path.Combine(music, "03.mp3"), "Summer", "Blue Afternoon"),
                new(Path.Combine(music, "gone.mp3"), "Starlit Arcade", "Pixel Garden"),
            };
            int asked = 0;
            var words = new SongWords(p => { asked++; return p.EndsWith("03.mp3") ? 100000u : 242000u; });
            string? First(string title, string artist, uint length) => words.Find(title, artist, length, library, Path.Combine(root, "lrc"), default)?.Lines[0].Text;
            Check(First("Blue Hour (Official Video)", "Paper Lantern - Topic", 241500) == "from the library", "a song of the library");
            Check(asked == 1, "only files with this title are measured");
            Check(First("Summer", "Blue Afternoon", 242000) == null, "another recording has other times");
            Check(First("Summer", "Blue Afternoon", 0) == "other length", "without a length the names decide");
            Check(First("Starlit Arcade", "Pixel Garden", 187000) == "by its name", "a file of the folder by its name");
            Check(First("빗소리 정류장 (가사)", "모래시계", 261000) == "by its tags", "a UTF-16 file by its tags");
            Check(First("빗소리 정류장", "모래시계", 200000) == null, "with another length");
            Check(First("Night Drive", "Paper Lantern", 174000) == null, "words that go on after the end");
            Check(words.Find("Plain", "Paper Lantern", 100000, library, Path.Combine(root, "lrc"), default) is { Timed: false, Lines.Count: 2 }, "words without times");
            Check(First("Nothing", "Nobody", 1000) == null && First("", "", 0) == null, "none");
            Check(words.Find("Blue Hour", "Pixel Garden", 0, [], Path.Combine(root, "no such folder"), default) == null, "a folder that is gone");
            // A large library stays quick.
            var many = Enumerable.Range(0, 20000).Select(i => new SongWords.Track($@"C:\none\{i}.mp3", $"Title number {i} (feat. {i})", "Artist " + i)).ToList();
            var time = System.Diagnostics.Stopwatch.StartNew();
            words.Find("Blue Hour (Official Video)", "Paper Lantern", 0, many, "", default);
            Check(time.ElapsedMilliseconds < 1500, "20,000 songs");
            Console.WriteLine($"  words: 20,000 songs looked through in {time.ElapsedMilliseconds} ms");
        }
        finally { Directory.Delete(root, true); }
    }

    private static byte[] Png(int w, int h, Func<int, int, uint> argb)
    {
        var data = new uint[w * h];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) data[y * w + x] = argb(x, y);
        var source = System.Windows.Media.Imaging.BitmapSource.Create(w, h, 96, 96, System.Windows.Media.PixelFormats.Bgra32, null, data, w * 4);
        var encoder = new System.Windows.Media.Imaging.PngBitmapEncoder();
        encoder.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(source));
        using var file = new MemoryStream();
        encoder.Save(file);
        return file.ToArray();
    }
    private static (int R, int G, int B) At(ushort[] p, int x, int y) => (p[y * 96 + x] & 31, p[y * 96 + x] >> 5 & 31, p[y * 96 + x] >> 10 & 31);

    private static void Covers()
    {
        // Plain colours in a place each: order of the channels and no shift.
        var p = SongCover.Make(SongCover.Decode(Png(300, 300, (x, y) => y < 150 ? x < 150 ? 0xffff0000 : 0xff00ff00 : x < 150 ? 0xff0000ff : 0xffffffff)))!;
        Check(p.All(v => (v & 0x8000) != 0), "bit 15");
        Check(At(p, 10, 10) == (31, 0, 0) && At(p, 80, 10) == (0, 31, 0) && At(p, 10, 80) == (0, 0, 31) && At(p, 80, 80) == (31, 31, 31), "red is in the low bits");
        // Fine black and white lines are half the light, which is 188 of 255 and not 128.
        p = SongCover.Make(SongCover.Decode(Png(960, 960, (x, y) => (y & 1) == 0 ? 0xffffffff : 0xff000000)))!;
        double mean = p.Average(v => v & 31);
        Check(Math.Abs(mean - 188 / 255d * 31) < .4, $"averaged in linear light ({mean:0.00})");
        // The pattern keeps the tone between two steps.
        p = SongCover.Make(SongCover.Decode(Png(96, 96, (_, _) => 0xff7b7b7b)))!;
        Check(Math.Abs(p.Average(v => v & 31) - 123 / 255d * 31) < .06 && p.Distinct().Count() == 2, "dithered");
        // A wide picture shows its middle, one with clear edges the cover inside.
        p = SongCover.Make(SongCover.Decode(Png(480, 270, (x, _) => x is >= 105 and < 375 ? 0xffffffff : 0xffff0000)))!;
        Check(p.All(v => v == 0xffff), "the middle of a wide picture");
        p = SongCover.Make(SongCover.Decode(Png(300, 300, (x, y) => x is < 33 or >= 267 ? 0 : y < 234 ? 0xff00ff00 : y > 260 ? 0xff000000 : 0)))!;
        Check(p.All(v => v == (0x8000 | 31 << 5)), "the cover without the mark below it");
        Check(SongCover.Make(SongCover.Decode(Png(20, 20, (_, _) => 0))) == null, "a clear picture is none");
        foreach (var (w, h) in new[] { (1, 1), (1, 300), (300, 1), (95, 95), (97, 97), (17, 23), (2000, 1500) })
            Check(SongCover.Make(SongCover.Decode(Png(w, h, (_, _) => 0xffffffff))) is { } any && any.All(v => v == 0xffff), $"{w} x {h}");
        // Damaged files.
        byte[] good = Png(64, 64, (x, y) => 0xff000000u | (uint)(x * y));
        var r = new Random(9);
        for (int i = 0; i < 400; i++)
        {
            var bad = good[..r.Next(good.Length + 1)];
            for (int n = r.Next(6); n > 0 && bad.Length > 0; n--) bad[r.Next(bad.Length)] = (byte)r.Next(256);
            SongCover.Make(SongCover.Decode(bad));
        }
        var huge = good.ToArray();
        BinaryPrimitives.WriteInt32BigEndian(huge.AsSpan(16), 60000);
        Check(SongCover.Decode(huge) == null && SongCover.Decode([]) == null && SongCover.Decode(new byte[100]) == null, "nothing to show");
        var time = System.Diagnostics.Stopwatch.StartNew();
        SongCover.Make(SongCover.Decode(Png(1000, 1000, (x, y) => 0xff000000u | (uint)(x * 77 ^ y))));
        Console.WriteLine($"  cover: 1000 x 1000 in {time.ElapsedMilliseconds} ms with writing it");
    }

    private static void History()
    {
        string folder = Path.Combine(Scratch(), "songs");
        try
        {
            Check(!SongHistory.Any(folder) && SongHistory.Read(folder, 2026, 12).Count == 0, "nothing yet");
            var at = new DateTime(2026, 12, 23, 21, 4, 10);
            SongHistory.Add(folder, new(at, 200, 242, "여름의\t시작\n", "파란 오후", ""));
            SongHistory.Add(folder, new(at.AddMinutes(5), 31, 0, "Blue Hour", "", "Night Bus"));
            SongHistory.Add(folder, new(at.AddDays(20), 31, 0, "January", "", ""));
            var read = SongHistory.Read(folder, 2026, 12);
            Check(read.SequenceEqual([new(at, 200, 242, "여름의 시작", "파란 오후", ""), new(at.AddMinutes(5), 31, 0, "Blue Hour", "", "Night Bus")]), "what was written");
            string file = SongHistory.FileOf(folder, 2026, 12);
            Check(File.ReadAllText(file) == "#songs 1\n2026-12-23T21:04:10\t200\t242\t여름의 시작\t파란 오후\t\n2026-12-23T21:09:10\t31\t0\tBlue Hour\t\tNight Bus\n", "the file itself");
            File.AppendAllText(file, "2026-12-23T21:09:10\t3");
            SongHistory.Add(folder, new(at.AddHours(1), 40, 0, "After", "", ""));
            File.AppendAllText(file, "\n\n\t\t\t\t\t\n2026-13-45T99:00:00\t1\t1\ta\tb\tc\n2025-12-01T00:00:00\t1\t1\ta\tb\tc\n2026-12-01T00:00:00\t-1\t99999999999\ta\tb\tc\n");
            Check(SongHistory.Read(folder, 2026, 12).Select(e => e.Title).SequenceEqual(["여름의 시작", "Blue Hour", "After"]), "damaged lines are left out");
            File.WriteAllText(Path.Combine(folder, "mine.tsv"), "x");
            File.WriteAllText(Path.Combine(folder, "my-ab.tsv"), "x");
            Check(SongHistory.Any(folder), "there is something");
            SongHistory.Clear(folder);
            Check(!SongHistory.Any(folder) && Directory.GetFiles(folder).Length == 2, "only its own files are deleted");
            Check(SongHistory.Counts(30000, 0) && !SongHistory.Counts(29000, 200000) && SongHistory.Counts(20000, 40000) && !SongHistory.Counts(19000, 40000), "what counts");
        }
        finally { Directory.Delete(Path.GetDirectoryName(folder)!, true); }
    }

    // A pretended player and a pretended DSi with everything between them.
    private static void Relay()
    {
        var posted = new System.Collections.Concurrent.ConcurrentQueue<Action>();
        var lyrics = SongLyrics.Parse("[00:01.00]하나\n[00:02.50]둘")!;
        var heard = new List<SongHistory.Entry>();
        int searches = 0;
        var relay = new SongRelay(posted.Enqueue,
            (s, _) => { searches++; return _ => s.Title == "Blue Hour" ? lyrics : null; },
            (_, _) => new(2, 2, Enumerable.Repeat((byte)255, 16).ToArray()));
        relay.Heard += heard.Add;
        var cable = new PretendedCable { Plugged = true };
        using var link = new SongLink(cable, "DSi Music");
        relay.Connect(link);
        long now = SongLink.Now, skipped = 0;
        PlayedState? own = null, other = null;
        void Steps(int ms, Func<bool>? until = null)
        {
            var t = System.Diagnostics.Stopwatch.StartNew();
            while (t.ElapsedMilliseconds < ms && until?.Invoke() != true)
            {
                while (posted.TryDequeue(out var a)) a();
                relay.Step(SongLink.Now + skipped, own, other);
                Thread.Sleep(10);
            }
            Check(until == null || until(), $"in {ms} ms");
        }
        bool Dsi(Func<PretendedDsi, bool> is_) { lock (cable.Dsi) return is_(cable.Dsi); }
        byte[] green = Png(100, 100, (_, _) => 0xff00ff00), red = Png(100, 100, (_, _) => 0xffff0000);
        var song = new PlayedSong("web", "Browser", "Blue Hour (Official Video)", "Paper Lantern", "");
        PlayedState Say(PlayedSong s, SongStatus status, long stamp, double place, double length = 242000) => new(s, status, SongCan.Seek | SongCan.Pause, stamp, place, length);
        other = Say(song with { Title = "Blue Hour" }, SongStatus.Playing, 1, 60000);
        Steps(3000, () => Dsi(d => d.Has(3) && d.Has(5) && d.Objects[5].Data.Length > 0));
        Check(Dsi(d => d.Songs[^1] == "Blue Hour|Paper Lantern||Browser" && d.State is { Status: 1, Can: 9, Length: 242000 } && d.State.Position is >= 60000 and < 63000), "title, place and controls");
        Check(relay.Words == lyrics && Dsi(d => !d.Has(4)), "words, and no picture yet");
        // The picture comes later and is another one after that.
        other = other with { Song = other.Song with { Picture = green } };
        Steps(5000, () => Dsi(d => d.Has(4) && d.Objects[4].Data.Length == 18436));
        Check(Dsi(d => d.Objects[4].Data[4] == 0xe0 && d.Objects[4].Data[5] == 0x83) && relay.Cover != null, "green");
        byte serial = 0;
        lock (cable.Dsi) serial = cable.Dsi.Objects[4].Serial;
        other = other with { Song = other.Song with { Picture = green.ToArray() } };
        Steps(400);
        Check(Dsi(d => d.Objects[4].Serial == serial && d.Songs.Count == 1), "the same picture is not sent twice");
        int reports = 0;
        lock (cable.Dsi) reports = cable.Dsi.Log.Count(l => l.Kind == 2);
        Steps(1000);
        Check(Dsi(d => d.Log.Count(l => l.Kind == 2) - reports <= 1), "a song that just plays is not told all the time");
        other = Say(other.Song, SongStatus.Paused, 1, 60000);
        Steps(300, () => Dsi(d => d.State.Status == 2));
        // This program starts to play: it started last.
        own = new(new(SongRelay.Own, "DSi Music", "여름의 시작", "파란 오후", "작은 라디오", null, @"C:\x.mp3"), SongStatus.Playing, SongCan.Seek, 0, 1000, 196000);
        other = Say(other.Song, SongStatus.Playing, 2, 61000);
        Steps(100);
        own = own with { Status = SongStatus.Paused };
        Steps(100);
        own = own with { Status = SongStatus.Playing };
        Steps(5000, () => Dsi(d => d.Songs[^1].StartsWith("여름의 시작|") && d.Has(4) && d.Has(5) && d.Objects[4].Data.Length > 0 && d.Objects[5].Data.Length == 0));
        own = own with { Status = SongStatus.Stopped };
        Steps(1000, () => Dsi(d => d.Songs[^1].StartsWith("Blue Hour|")));
        // One that has no picture says so after a while. 40 s of it count.
        own = null;
        other = Say(song with { Title = "Night Drive" }, SongStatus.Playing, 3, 0, 174000);
        Steps(3000, () => Dsi(d => d.Songs[^1].StartsWith("Night Drive") && d.Has(4) && d.Objects[4].Data.Length == 0));
        heard.Clear();
        for (int i = 0; i < 40; i++) { skipped += 1000; other = other with { Stamp = other.Stamp + 1, Position = other.Position + 1000 }; relay.Step(SongLink.Now + skipped, own, other); }
        other = null;
        Steps(50);
        Check(heard.Count == 1 && heard[0] is { Title: "Night Drive", Length: 174 } && heard[0].Seconds is >= 40 and < 46, "one song heard");
        Check(relay.Song == null && relay.Cover == null, "nothing plays");
        Steps(1000, () => Dsi(d => d.State.Status == 0));
        // Heard for a moment only, then the same song twice in a row.
        other = Say(song, SongStatus.Playing, 50, 0, 174000);
        relay.Step(SongLink.Now + skipped, null, other);
        for (int round = 0; round < 2; round++)
            for (int i = 0; i <= 170; i += 5) { skipped += 5000; other = other with { Stamp = other.Stamp + 1, Position = i * 1000 }; relay.Step(SongLink.Now + skipped, null, other); }
        relay.Stop();
        Check(heard.Count == 3 && heard[1].Title == song.Title && heard[1].Seconds is > 160 and < 185, "each time from the start is one time");
        // A song without any name is none.
        relay.Step(SongLink.Now + skipped, null, Say(new("x", "", "", "", ""), SongStatus.Playing, 1, 0));
        Check(relay.Song == null, "no name, no song");
        // Skipping through songs quickly leaves no words of an old one.
        for (int i = 0; i < 200; i++)
        {
            relay.Step(SongLink.Now + skipped, null, Say(song with { Title = i % 2 == 0 ? "Blue Hour" : "Skip " + i, Picture = i % 3 == 0 ? red : null }, SongStatus.Playing, i, 0));
            if (i % 7 == 0) while (posted.TryDequeue(out var a)) a();
        }
        other = Say(song with { Title = "Skip 199", Picture = null }, SongStatus.Playing, 199, 0);
        Steps(2500, () => relay.WordsKnown && Dsi(d => d.Songs[^1].StartsWith("Skip 199") && d.Has(5) && d.Has(4)));
        Check(relay.Words == null && relay.Cover == null && Dsi(d => d.Objects[5].Data.Length == 0 && d.Objects[4].Data.Length == 0), "nothing of the songs before");
    }
}
