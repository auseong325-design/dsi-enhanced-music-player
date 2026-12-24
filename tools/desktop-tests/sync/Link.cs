using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// SyncTests --link WORK CLIENT PLAIN
//   CLIENT  the console's end of the link in WSL with the real records of the card (tests/wifi/client.c, MATCH_CARD)
//   PLAIN   the same without them: it answers like a player before 0.62
// TLS, the requests and all files are the real ones. Only the radio is a pipe.
internal static partial class Program
{
    private sealed class Console0(DeviceLink link, string program) : IAsyncDisposable
    {
        private readonly TcpClient tcp = new() { NoDelay = true };
        private Process? process;
        private Task pipes = Task.CompletedTask;
        private static async Task Relay(Stream from, Stream to)
        {
            try { await from.CopyToAsync(to); }
            catch (Exception e) when (e is IOException or ObjectDisposedException) { }
            finally { try { to.Close(); } catch (IOException) { } }
        }
        internal async Task<Console0> Start(long cut)
        {
            await tcp.ConnectAsync(IPAddress.Loopback, Identity.Port);
            var start = new ProcessStartInfo("wsl.exe") { CreateNoWindow = true, UseShellExecute = false, RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true };
            foreach (string arg in new[] { "-d", "Ubuntu", "--exec", program, "card/" }) start.ArgumentList.Add(arg);
            if (cut > 0) start.ArgumentList.Add(cut.ToString());
            process = Process.Start(start)!;
            var log = process.StandardError.ReadToEndAsync();
            pipes = Task.WhenAll(Relay(process.StandardOutput.BaseStream, tcp.GetStream()), Relay(tcp.GetStream(), process.StandardInput.BaseStream), log.ContinueWith(t => Log = t.Result, TaskScheduler.Default));
            for (var watch = Stopwatch.StartNew(); !link.View.Connected && !process.HasExited; await Task.Delay(15))
                if (watch.Elapsed.TotalSeconds > 20) throw new TimeoutException("no connection: " + link.View.LastResult);
            return this;
        }
        internal string Log = "";
        public async ValueTask DisposeAsync()
        {
            tcp.Close();
            if (process is { HasExited: false }) try { await process.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5)); } catch (TimeoutException) { process.Kill(true); }
            await pipes.WaitAsync(TimeSpan.FromSeconds(8));
            for (var watch = Stopwatch.StartNew(); link.View.Connected && watch.Elapsed.TotalSeconds < 8;) await Task.Delay(15);
            Check(!Log.Contains("Sanitizer") && !Log.Contains("runtime error"), Log);
        }
    }

    private static string[] Lines(string text) => text.TrimEnd('\n').Split('\n');
    private static async Task Link(string client, string plain)
    {
        Directory.SetCurrentDirectory(work);
        foreach (string d in new[] { "card/roms", "card/_dsimusic", "inbox", "books", "pc" }) Directory.CreateDirectory(d);
        File.WriteAllText("card/roms/dsi_music.nds", "fixture");
        string card = Path.GetFullPath("card"), books = Path.GetFullPath("books"), pc = Path.GetFullPath("pc"), root = Path.Combine(pc, "모음");
        using var paired = Identity.Pair(Path.GetFullPath("key/pc.dat"), "card", true);
        using var link = new DeviceLink(Path.GetFullPath("key/pc.dat"), Path.GetFullPath("inbox"));
        link.ListenForTest();
        File.WriteAllBytes("beacon.bin", paired.Beacon(IPAddress.Parse("192.168.137.1")));
        Task<Console0> On(long cut = 0, string? program = null) => new Console0(link, program ?? client).Start(cut);

        // An older player says so, and the rest of the session goes on.
        await using (await On(0, plain))
        {
            CardError? told = null;
            try { _ = new LinkCard(link); } catch (CardError e) { told = e; }
            Check(told is { Gone: false } && told.Message.Contains("1.0 이상") && told.English.Contains("1.0 or later"), "older player: " + told);
            link.Control(Transport.Toggle);
            for (var watch = Stopwatch.StartNew(); link.View.PositionMs != 1000; await Task.Delay(20)) Check(watch.Elapsed.TotalSeconds < 5, "the remote control still works");
            Check(link.View.Connected && !Directory.Exists("card/_dsimusic/heard"), "still there");
        }
        Console.WriteLine("PASS a player before 0.62 is told about politely, the session goes on");

        int[] sizes = [0, 1, 700, 15872, 15873, 196608, 196609, 1_300_000];
        for (int i = 0; i < 40; i++) Put(Path.Combine(root, $"가수 {i % 5}", $"{i:00} 노래.mp3"), Song(i, sizes[i % sizes.Length]));
        string list = Path.Combine(pc, "여름.m3u8"), lone = Path.Combine(pc, "Lone", "one.flac");
        Put(lone, Song(77, 40_000));
        File.WriteAllText(list, "#EXTM3U\nLone/one.flac\n모음/가수 1/01 노래.mp3\n");
        var lists = new[] { new SyncList { Path = root }, new SyncList { Path = list } };
        uint id;
        await using (await On())
        {
            var used = new LinkCard(link);
            id = used.Id;
            Check(id != 0 && HeardSwitch.Load(card) is { On: false } s && s.Me == id && used is { Counts: false, Free: > 0 }, "who the card is");
            var book = SyncBook.Load(books, id);
            var plan = SyncMusic.Compare(used, book, lists);
            var watch = Stopwatch.StartNew();
            var done = SyncMusic.Apply(used, book, plan);
            Check(plan.Send.Count == 41 && done is { Sent: 41, Failed: 0 } && used.FilesSent == 42, $"all {plan.Send.Count} {done} {used.FilesSent}");
            Console.WriteLine($"     {used.BytesSent >> 10} KiB in {watch.ElapsedMilliseconds} ms");
            foreach (string f in Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories)) Equal(f, Path.Combine(card, "music/모음", Path.GetRelativePath(root, f)), f);
            Equal(lone, Path.Combine(card, "music/Lone/one.flac"), "the playlist's own song");
            Check(File.ReadAllText(Path.Combine(card, "music/여름.m3u8")).Contains("Lone/one.flac"), "playlist");
            plan = SyncMusic.Compare(used, book, lists);
            Check(plan is { Empty: true, Same: 41 }, "nothing to do");
            // The same card in this PC's reader: the same book, nothing to send either.
            var plugged = new FolderCard(card);
            Check(plugged.Id == id && SyncMusic.Compare(plugged, SyncBook.Load(books, id), lists) is { Empty: true, Same: 41 }, "the same card, plugged in");

            string[] songs = [.. Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories).Order(StringComparer.Ordinal)];
            for (int i = 0; i < 3; i++) File.WriteAllBytes(songs[i * 9 + 1], Song(900 + i, 30_000 + i));
            File.Delete(songs[20]);
            lists[0].Remove = true;
            int before = used.FilesSent;
            plan = SyncMusic.Compare(used, book, lists);
            done = SyncMusic.Apply(used, book, plan);
            Check(done is { Sent: 3, Removed: 1, Failed: 0 } && used.FilesSent == before + 3 && Below(card, "_dsimusic/trash").Length == 1 && Below(card, "_dsimusic/wifi").All(f => !f.EndsWith(".part")), $"three and one {done}");
        }
        Console.WriteLine("PASS songs over TLS: only what changed, the trash, a playlist, and the same card in a reader");

        // The console goes off at any byte. Nothing half has a name, the rest goes the next time.
        byte[] first = Song(501, 1_500_000), second = Song(502, 1_500_000);
        string big = Path.Combine(root, "big.flac"), there = Path.Combine(card, "music/모음/big.flac");
        File.WriteAllBytes(big, first);
        int cuts = 0, parts = 0;
        var random = new Random(7);
        foreach (byte[] now in new[] { first, second })
        {
            File.WriteAllBytes(big, now);
            for (int round = 0; ; round++)
            {
                Check(round < 14, "never done");
                Exception? why = null;
                await using (await On(6_000 + 90_000 * round + random.Next(40_000)))
                    try
                    {
                        var used = new LinkCard(link);
                        var book = SyncBook.Load(books, used.Id);
                        why = SyncMusic.Apply(used, book, SyncMusic.Compare(used, book, lists)).Why;
                    }
                    catch (CardError e) { why = e; }
                bool named = File.Exists(there);
                if (named) { byte[] got = File.ReadAllBytes(there); Check(got.AsSpan().SequenceEqual(now) || got.AsSpan().SequenceEqual(first), $"round {round}: a half file"); }
                else Check(now == first, "the old file left before the new one was complete");
                if (Below(card, "_dsimusic/wifi").Any(f => f.EndsWith(".part"))) parts++;
                if (why == null) break;
                Check(why is CardError { Gone: true }, "cut: " + why);
                cuts++;
            }
            Equal(big, there, "whole again");
        }
        Check(cuts >= 6 && parts >= 3 && Below(card, "_dsimusic/wifi").All(f => !f.EndsWith(".part")), $"cuts {cuts} {parts}");
        Console.WriteLine($"PASS {cuts} connections cut inside a song: it went on each time, no half file had a name");

        await using (await On())
        {
            var used = new LinkCard(link);
            var song = used.Song()!;
            Check(song is { Song: "music/Now/now.mp3", Title: "바다의 노래", Artist: "DSi 테스트", At: 83000, Length: 248 }, "the song there");
            used.Leave(new ResumePoint { Song = "music/모음/big.flac", Title = "Big\tone", Artist = "가수", At = 61_500, Length = 200, When = DrawerStore.Minutes(DateTime.Now) });
            var left = ResumePoint.Parse(CardRecord.Read(Path.Combine(card, ResumePoint.File), ResumePoint.Limit)!)!;
            Check(left is { Song: "music/모음/big.flac", Title: "Big one", At: 61_500, Length: 200, Done: false }, "the song from here");

            // A month larger than one request, twice.
            string songs = Dir("songs"), mine = Dir("months");
            uint t = DrawerStore.Minutes(2026, 12, 3, 20, 0);
            var month = new HeardMonth(2026, 12);
            for (uint i = 0; i < 300; i++) month.Add(0x22, $"music/모음/어느 가수의 긴 폴더 이름/{i:000}.mp3", 0, $"노래 {i}", "가수", 180 + i, t + i);
            month.Save(mine);
            File.WriteAllText(Path.Combine(songs, "2026-12.tsv"), "#songs 1\n2026-12-04T10:00:00\t190\t200\t노래 7\t가수\tAlbum\n2026-12-04T11:00:00\t40\t0\tB side\t\t\n");
            for (int round = 0; round < 2; round++)
            {
                Check(SyncHeard.Merge(used, mine, songs, (_, _, _) => null).Contains((2026, 12)), "month");
                Same(new FolderCard(card).Month(2026, 12)!.Text().Order().ToArray(), HeardMonth.Load(mine, 2026, 12)!.Text().Order().ToArray(), "the same on both sides");
            }
            Check(used.Month(2026, 12)!.Songs.Count == 302, "all rows");
            // Deleted here: the PC's two go from the card, one new song counts, the rest stays.
            Check(SyncHeard.Forget(mine), "delete");
            File.WriteAllText(Path.Combine(songs, "2026-12.tsv"), "#songs 1\n2026-12-24T10:00:00\t190\t200\t노래 9\t가수\tAlbum\n");
            for (int round = 0; round < 2; round++)
            {
                SyncHeard.Merge(used, mine, songs, (_, _, _) => null);
                Same(new FolderCard(card).Month(2026, 12)!.Text().Order().ToArray(), HeardMonth.Load(mine, 2026, 12)!.Text().Order().ToArray(), "the same after the deletion");
            }
            Check(used.Month(2026, 12) is { Songs.Count: 301, Gone.Count: 1 } left9 && left9.Songs.Count(s => s.Me != 0x22) == 1, "deleted on the card");
        }
        Console.WriteLine("PASS the song and its place both ways, 302 rows of a month in parts, twice the same, and deleted history goes there too");

        // The drawer, there and back.
        string drawer = Path.Combine(card, "Drawer"), copy = Path.Combine(pc, "Drawer");
        Page(drawer, "2026-12/1201-1000.txt", "one", "First");
        Page(drawer, "2026-12/1202-1000.png", "picture", "둘째", "words");
        Put(Path.Combine(drawer, "GIF/film.gif"), Song(3, 60_000));
        Directory.CreateDirectory(copy);
        await using (await On())
        {
            var used = new LinkCard(link);
            var book = SyncBook.Load(books, id);
            SyncDrawer.Plan Look() => SyncDrawer.Compare(used, book, new DrawerStore(copy));
            var r = SyncDrawer.ToPc(used, book, Look());
            Check(r is { Done: 3, Failed: 0 } && Title(copy, "2026-12/1202-1000.png") == "둘째", $"to the PC {r}");
            foreach (string f in new[] { "2026-12/1201-1000.txt", "2026-12/1202-1000.png", "2026-12/1202-1000.txt", "GIF/film.gif" }) Equal(Path.Combine(drawer, f), Path.Combine(copy, f), f);
            Check(Look() is { ToPc: 0, ToCard: 0 }, "settled");
            Page(copy, "2026-12/1201-1000.txt", "one, longer", "Longer");
            Page(copy, "2026-12/1202-1000.png", "picture here", "여기", "words here");
            Page(drawer, "2026-12/1202-1000.png", "picture there!", "거기", "words there");
            r = SyncDrawer.ToCard(used, book, Look());
            Check(r is { Done: 2, Twice: 1, Failed: 0 } && File.ReadAllText(Path.Combine(drawer, "2026-12/1201-1000.txt")) == "one, longer" && Title(drawer, "2026-12/1201-1000.txt") == "Longer", $"to the card {r}");
            Check(File.ReadAllText(Path.Combine(drawer, "2026-12/1202-1000.png")) == "picture there!" && File.ReadAllText(Path.Combine(drawer, "2026-12/1202-1000-2.png")) == "picture here" &&
                Title(drawer, "2026-12/1202-1000-2.png") == "여기" && Title(drawer, "2026-12/1202-1000.png") == "거기", "both stay");
            Check(Look() is { ToCard: 0 }, "settled again");
            Check(Thrown(drawer) is [{ Title: "First", From: "2026-12/1201-1000.txt" } first1] && File.ReadAllText(Path.Combine(drawer, first1.File)) == "one", "the page before is in the trash of the console");

            // A save that was cut off on the console is finished before the PC looks.
            string page = Path.Combine(drawer, "2026-12/1201-1000.txt");
            File.Move(page, page + ".dsold");
            File.WriteAllText(page + ".dsnew", "the newest, never seen here");
            r = SyncDrawer.ToCard(used, book, Look());
            Check(r.Done == 0 && File.ReadAllText(page) == "the newest, never seen here" && Below(card, "Drawer/2026-12").All(f => !f.Contains(".ds")), $"finished first {r}");
            r = SyncDrawer.ToPc(used, book, Look());
            Check(r is { Failed: 0 } && File.ReadAllText(Path.Combine(copy, "2026-12/1201-1000.txt")) == "the newest, never seen here" && Thrown(copy).Any(n => n.Title == "Longer"), $"and here {r}");

            // The lists of the desk, line by line, to the card and back.
            Put(Path.Combine(drawer, "Todo.txt"), "[ ] milk\n[ ] tea\n"u8.ToArray());
            SyncDrawer.ToPc(used, book, Look());
            File.WriteAllText(Path.Combine(drawer, "Todo.txt"), "[x] milk\n[ ] tea\n[ ] jam\n");
            File.WriteAllText(Path.Combine(copy, "Todo.txt"), "[ ] milk\n[ ] tea\n[ ] a stamp\n");
            r = SyncDrawer.ToCard(used, book, Look());
            string both = File.ReadAllText(Path.Combine(drawer, "Todo.txt"));
            Check(r is { Failed: 0 } && Lines(both).Order().SequenceEqual(["[ ] a stamp", "[ ] jam", "[ ] tea", "[x] milk"]) && Thrown(drawer).Any(n => n.From == "/Drawer/Todo.txt"), $"joined {r} {both}");
            SyncDrawer.ToPc(used, book, Look());
            Check(File.ReadAllText(Path.Combine(copy, "Todo.txt")) == both, "the same here");

            // Many notes at once, some with a photo: their entries go in a few requests.
            for (int i = 0; i < 150; i++)
            {
                Page(copy, $"2026-11/11{i % 28 + 1:00}-10{i % 60:00}-{i}.txt", "note " + i, $"제목이 조금 긴 메모 {i}");
                if (i % 10 == 0) Put(Path.Combine(copy, $"2026-11/11{i % 28 + 1:00}-10{i % 60:00}-{i}-p.jpg"), Song(i, 700));
            }
            r = SyncDrawer.ToCard(used, book, Look());
            Check(r is { Done: 150, Failed: 0 } && Below(card, "Drawer/2026-11").Length == 166, $"many {r} {Below(card, "Drawer/2026-11").Length}");
            foreach (string f in Below(copy, "2026-11")) if (!f.EndsWith("month.ini")) Equal(Path.Combine(copy, f), Path.Combine(drawer, f), f);
            var notes = new DrawerStore(drawer).List(out _).Where(n => n.Folder == "2026-11").ToArray();
            Check(notes.Length == 150 && notes.All(n => n.Title == "제목이 조금 긴 메모 " + Path.GetFileNameWithoutExtension(n.Name).Split('-')[2] && n.Pin == 1), "all entries");
            Check(Look() is { ToCard: 0, ToPc: 0 }, "settled at last");
            // Another PC has its own folder.
            var owners = SyncOwners.Parse(used.ReadOwners());
            Check(owners.Folders.GetValueOrDefault("모음") == book.Me && SyncOwners.Parse(File.ReadAllBytes(Path.Combine(card, SyncOwners.File)) is { } raw ? CardRecord.Read(Path.Combine(card, SyncOwners.File), 60000) ?? raw : null).Folders.Count == owners.Folders.Count, "whose folder it is");
            var theirs = SyncBook.Load(Dir("books of another PC"), id);
            string album = Path.Combine(Dir("another PC"), "모음");
            Put(Path.Combine(album, "theirs.mp3"), Song(700, 4000));
            int mine = Below(card, "music/모음").Length;
            var sent = SyncMusic.Apply(used, theirs, SyncMusic.Compare(used, theirs, [new SyncList { Path = album, Remove = true }]));
            Check(sent is { Sent: 1, Removed: 0, Failed: 0 } && File.Exists(Path.Combine(card, "music/모음 (2)/theirs.mp3")) && Below(card, "music/모음").Length == mine, $"another PC {sent}");
        }
        Console.WriteLine("PASS the drawer over TLS, there and back: both sides changed keeps both, what is replaced goes to the drawer's trash, cut saves, lists of the desk, 150 notes; two PCs");

        // The console goes off while a page is replaced there.
        Page(drawer, "2026-10/1001-1000.png", new string('a', 40_000), "Before", "words before");
        await using (await On())
        {
            var used = new LinkCard(link);
            var book = SyncBook.Load(books, id);
            SyncDrawer.ToPc(used, book, SyncDrawer.Compare(used, book, new DrawerStore(copy)));
        }
        Page(copy, "2026-10/1001-1000.png", new string('b', 60_000), "After", "words after");
        int gone = 0;
        for (int round = 0; ; round++)
        {
            Check(round < 20, "never done");
            Exception? why = null;
            await using (await On(9_000 + 9_000 * round + random.Next(4_000)))
                try
                {
                    var used = new LinkCard(link);
                    var book = SyncBook.Load(books, id);
                    why = SyncDrawer.ToCard(used, book, SyncDrawer.Compare(used, book, new DrawerStore(copy))).Why;
                }
                catch (CardError e) { why = e; }
            var store = new DrawerStore(drawer);
            store.RecoverAll("Trash");
            string? at = Thrown(drawer).FirstOrDefault(n => n.Title == "Before")?.File ?? "2026-10/1001-1000.png", now = Path.Combine(drawer, "2026-10/1001-1000.png");
            Check(File.ReadAllText(Path.Combine(drawer, at))[0] == 'a' && File.ReadAllText(Path.Combine(drawer, Path.ChangeExtension(at, ".txt"))) == "words before", $"round {round}: the page before");
            Check(!File.Exists(now) || File.ReadAllText(now).Length is 40_000 or 60_000, $"round {round}: half a page");
            if (why == null) break;
            Check(why is CardError { Gone: true }, "cut: " + why);
            gone++;
        }
        Check(gone >= 2 && File.ReadAllText(Path.Combine(drawer, "2026-10/1001-1000.png"))[0] == 'b' && File.ReadAllText(Path.Combine(drawer, "2026-10/1001-1000.txt")) == "words after" && Title(drawer, "2026-10/1001-1000.png") == "After" &&
            Pages(drawer).Count(f => f.StartsWith("2026-10/")) == 2, $"after {gone} cuts: {string.Join(' ', Below(drawer, "2026-10"))}");
        Console.WriteLine($"PASS a page replaced over {gone} cut connections: the old one whole in the trash, the new one whole in its place");
        link.Stop();
        await link.Service!;
    }
}
