using System.Security.Cryptography;
using DsiMusic.Desktop;

internal static partial class Program
{
    private static byte[] Song(int seed, int size = 2500)
    {
        var data = new byte[size];
        new Random(seed).NextBytes(data);
        return data;
    }
    private static void Put(string path, byte[] data)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllBytes(path, data);
    }
    // A card as the installer leaves it.
    private static string NewCard(string name = "card")
    {
        string card = Dir(name);
        Directory.CreateDirectory(Path.Combine(card, "_dsimusic", "wifi"));
        return card;
    }
    private static SyncPlan Sync(string card, string books, SyncList[] lists, out SyncMusic.Result result, out FolderCard used)
    {
        used = new FolderCard(card);
        var book = SyncBook.Load(books, used.Id);
        var plan = SyncMusic.Compare(used, book, lists);
        result = SyncMusic.Apply(used, book, plan);
        return plan;
    }
    private static void Equal(string a, string b, string what) => Check(File.Exists(b) && File.ReadAllBytes(a).AsSpan().SequenceEqual(File.ReadAllBytes(b)), what);
    private static string[] Below(string root, string folder) => !Directory.Exists(Path.Combine(root, folder)) ? [] :
        [.. Directory.EnumerateFiles(Path.Combine(root, folder), "*", SearchOption.AllDirectories).Select(f => Path.GetRelativePath(root, f).Replace('\\', '/')).Order(StringComparer.Ordinal)];

    private static void Music()
    {
        string pc = Dir("pc"), card = NewCard(), books = Dir("books"), root = Path.Combine(pc, "모음");
        for (int i = 0; i < 1000; i++) Put(Path.Combine(root, $"가수 {i % 40:00}", $"Album {i % 120:000}", $"{i:000} 노래 {i}.mp3"), Song(i));
        for (int i = 0; i < 40; i++) Put(Path.Combine(root, $"가수 {i:00}", $"Album {i:000}", "cover.jpg"), Song(5000 + i, 900));
        Put(Path.Combine(root, "photos", "a.jpg"), Song(1));      // no music beside it
        Put(Path.Combine(root, "가수 00", "readme.docx"), Song(1));
        var lists = new[] { new SyncList { Path = root } };
        var watch = System.Diagnostics.Stopwatch.StartNew();
        var plan = Sync(card, books, lists, out var done, out var used);
        Check(plan.Send.Count == 1040 && done is { Sent: 1040, Failed: 0 } && used.FilesSent == 1040, $"first: {plan.Send.Count} {done}");
        foreach (string f in Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories))
            Equal(f, Path.Combine(card, "music", "모음", Path.GetRelativePath(root, f)), f);
        Check(!File.Exists(Path.Combine(card, "music/모음/photos/a.jpg")) && Below(card, "_dsimusic/wifi").Length == 0, "only music");
        plan = Sync(card, books, lists, out done, out used);
        Check(plan is { Empty: true, Same: 1040 } && used.FilesSent == 0, "nothing to do");
        long first = watch.ElapsedMilliseconds;

        // 1,000 songs, 10 changed: exactly 10 go.
        var songs = Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories).Order(StringComparer.Ordinal).ToArray();
        for (int i = 0; i < 10; i++) File.WriteAllBytes(songs[i * 97], Song(9000 + i, i % 2 == 0 ? 2500 : 2600));
        // Touched, but the same inside: nothing to send.
        for (int i = 0; i < 5; i++) File.SetLastWriteTimeUtc(songs[i * 97 + 1], DateTime.UtcNow.AddDays(-i - 3));
        watch.Restart();
        plan = Sync(card, books, lists, out done, out used);
        Check(plan.Send.Count == 10 && plan.Send.All(s => s is { What: SyncWhat.Changed, Keep: false }) && done.Sent == 10 && used.FilesSent == 10 && plan.Same == 1030, $"ten: {plan.Send.Count} {used.FilesSent}");
        long ten = watch.ElapsedMilliseconds;
        foreach (string f in songs) Equal(f, Path.Combine(card, "music", "모음", Path.GetRelativePath(root, f)), f);
        Check(Below(card, "_dsimusic/trash").Length == 0, "what came from here needs no trash");

        // Gone here. Stays there until the list says otherwise, and then in the trash.
        foreach (string f in songs[500..505]) File.Delete(f);
        plan = Sync(card, books, lists, out done, out used);
        Check(plan is { Empty: true, Gone.Count: 5 } && done.Removed == 0 && Below(card, "music").Length == 1040, $"gone: {plan.Gone.Count}");
        lists[0].Remove = true;
        plan = Sync(card, books, lists, out done, out used);
        Check(done is { Removed: 5, Sent: 0 } && Below(card, "music").Length == 1035 && Below(card, "_dsimusic/trash").Length == 5, "into the trash");
        plan = Sync(card, books, lists, out done, out used);
        Check(plan is { Empty: true, Gone.Count: 0 }, "once");

        // A folder that is not there now does not clear the card.
        Directory.Move(root, root + "x");
        plan = Sync(card, books, lists, out done, out used);
        Check(plan is { Empty: true, Gone.Count: 0, Left.Count: 1 } && Below(card, "music").Length == 1035, "unplugged");
        Directory.Move(root + "x", root);

        // No records: the contents decide. Files put by hand are found where they are.
        string second = NewCard("by hand"), none = Dir("no books");
        foreach (string f in Directory.EnumerateFiles(root, "*.mp3", SearchOption.AllDirectories)) Put(Path.Combine(second, "music", "mine", Path.GetFileName(f)), File.ReadAllBytes(f));
        lists[0].Remove = false;
        plan = Sync(second, none, lists, out done, out used);
        Check(plan.Same == 995 && plan.Send.Count == 40 && plan.Send.All(s => s.Pc.EndsWith(".jpg")), $"by hand: {plan.Same} {plan.Send.Count}");

        // The card has its own version: that one goes to the trash.
        string there = Path.Combine(card, "music", "모음", Path.GetRelativePath(root, songs[0]));
        byte[] own = Song(77, 3000);
        File.WriteAllBytes(there, own);
        plan = Sync(card, books, lists, out done, out used);
        Check(plan.Send is [{ What: SyncWhat.Changed, Keep: true }] && done.Sent == 1, "changed there");
        Equal(songs[0], there, "ours again");
        Check(Below(card, "_dsimusic/trash").Any(f => File.ReadAllBytes(Path.Combine(card, f)).AsSpan().SequenceEqual(own)), "theirs kept");

        // Playlists: songs of the folder are not sent twice, others get a place by their album.
        string list = Path.Combine(pc, "밤.m3u8"), other = Path.Combine(pc, "elsewhere", "B: side");
        string extra = Path.Combine(pc, "elsewhere", "B side", "extra?.mp3".Replace("?", "")), twin = Path.Combine(pc, "elsewhere2", "B side", "extra.mp3");
        Put(extra, Song(400)); Put(twin, Song(401));
        File.WriteAllText(list, "#EXTM3U\r\n" + Path.GetRelativePath(pc, songs[3]) + "\r\n" + extra + "\r\n" + twin + "\r\nnot there.mp3\r\nhttp://example.invalid/a.mp3\r\n");
        var both = new[] { lists[0], new SyncList { Path = list, Remove = true } };
        plan = Sync(card, books, both, out done, out used);
        Check(plan.Send.Count == 2 && plan.Lists.Count == 1 && done.Failed == 0 && plan.Left.Count == 1, $"playlist: {plan.Send.Count} {plan.Left.Count}");
        string text = File.ReadAllText(Path.Combine(card, "music", "밤.m3u8"));
        var lines = text.Split('\n');
        Check(lines.Length == 5 && lines[1].StartsWith("모음/") && lines[2] == "B side/extra.mp3" && lines[3] == "B side/extra (2).mp3", text);
        Check(lines[1..4].All(l => File.Exists(Path.Combine(card, "music", l))), "the list finds its songs");
        Check(Sync(card, books, both, out _, out _).Empty, "the list is the same");
        // Off the list: only a song that no other list has.
        File.WriteAllText(list, "#EXTM3U\r\n" + extra + "\r\n");
        plan = Sync(card, books, both, out done, out used);
        Check(done is { Removed: 1, Sent: 0 } && plan.Lists.Count == 1 && File.Exists(Path.Combine(card, "music", lines[1])) && !File.Exists(Path.Combine(card, "music/B side/extra (2).mp3")), $"off the list {done}");

        // Names that a card cannot have
        foreach (var (name, want) in new[] { ("a.mp3", "a.mp3"), ("con.mp3", "_con.mp3"), (" .hidden", "_hidden"), ("a\u202eb.mp3", "a_b.mp3"), ("x?.mp3", "x_.mp3"), ("end. ", "end"),
            (new string('가', 90) + ".flac", new string('가', 38) + ".flac") })
            Check(SyncMusic.CardName(name) == want, $"{name} -> {SyncMusic.CardName(name)}");
        Console.WriteLine($"PASS 1,000 songs: all in {first} ms, 10 changed in {ten} ms and exactly 10 sent; playlists, songs put by hand, trash");
    }

    private static void MusicCuts()
    {
        string pc = Dir("pc cuts"), album = Path.Combine(pc, "Album"), list = Path.Combine(pc, "List.m3u8");
        byte[][] was = [Song(1, 700_000), Song(2), Song(3), Song(4)], now = [Song(11, 700_000), Song(2), Song(13, 300_000), Song(5, 1)];
        string[] names = ["one.mp3", "two.mp3", "three.mp3", "five.mp3"];
        void Fill(byte[][] set) { for (int i = 0; i < 4; i++) Put(Path.Combine(album, names[i]), set[i]); }
        int most = 0;
        string books = "";
        var lists = new[] { new SyncList { Path = album, Remove = true }, new SyncList { Path = list } };
        long sent = 0;
        int steps = EveryCut(() =>
        {
            foreach (string f in Directory.EnumerateFiles(pc, "*", SearchOption.AllDirectories)) File.Delete(f);
            Fill(was);
            Put(Path.Combine(album, "four.mp3"), Song(4));
            File.WriteAllText(list, "Album/one.mp3\nAlbum/four.mp3\n");
            string card = NewCard("cut");
            books = Dir("cut books");
            Sync(card, books, lists, out _, out _);
            Fill(now);
            File.Delete(Path.Combine(album, "four.mp3"));
            File.WriteAllText(list, "Album/one.mp3\nAlbum/five.mp3\nAlbum/three.mp3\n");
            // The date alone may not tell on a card with steps of two seconds.
            for (int i = 0; i < 4; i++) File.SetLastWriteTimeUtc(Path.Combine(album, names[i]), DateTime.UtcNow.AddMinutes(-i));
            return card;
        }, card => { Sync(card, books, lists, out var r, out _); if (r.Why != null) throw r.Why; }, (card, cut) =>
        {
            for (int i = 0; i < 4; i++)
            {
                string f = Path.Combine(card, "music", "Album", names[i]);
                if (!File.Exists(f)) { Check(i == 3 || Below(card, "_dsimusic/trash").Length > 0, $"cut {cut}: {names[i]} is nowhere"); continue; }
                byte[] there = File.ReadAllBytes(f);
                Check(there.AsSpan().SequenceEqual(was[i]) || there.AsSpan().SequenceEqual(now[i]), $"cut {cut}: half of {names[i]} under its name");
            }
            Check(new[] { "Album/four.mp3" }.All(f => File.Exists(Path.Combine(card, "music", f)) || File.Exists(Path.Combine(card, "_dsimusic/trash/music", f))), $"cut {cut}: four is gone");
            Sync(card, books, lists, out var r, out var used);
            sent = used.BytesSent;
            Check(r.Failed == 0, $"cut {cut}: next try {r.Why}");
            for (int i = 0; i < 4; i++) Equal(Path.Combine(album, names[i]), Path.Combine(card, "music", "Album", names[i]), $"cut {cut}: {names[i]} after the next try");
            Check(!File.Exists(Path.Combine(card, "music/Album/four.mp3")) && Below(card, "music").Length == 5, $"cut {cut}: {string.Join(", ", Below(card, "music"))}");
            Check(File.ReadAllText(Path.Combine(card, "music/List.m3u8")) == "#EXTM3U\nAlbum/one.mp3\nAlbum/five.mp3\nAlbum/three.mp3\n", "list");
            Check(Below(card, "_dsimusic/wifi").Length == 0, $"cut {cut}: a part is left");
            Check(Sync(card, books, lists, out _, out _).Empty, $"cut {cut}: something is left to do");
            most = Math.Max(most, cut);
        });
        Check(steps > 15 && sent == 0, $"steps {steps}");

        // In the middle of a song: only the rest goes the next time.
        string big = Path.Combine(pc, "Big", "big.flac"), other = NewCard("resume");
        Put(big, Song(99, 3_000_000));
        lists = [new SyncList { Path = Path.Combine(pc, "Big") }];
        books = Dir("resume books");
        long before = 0;
        for (int cut = 0; cut < 40; cut++)
        {
            int left = cut == 0 ? 12 : 6;       // the first time also says whose folder it is
            CardDisk.Step = _ => { if (left-- <= 0) throw new CardGone(); };
            var card = new FolderCard(other);
            var book = SyncBook.Load(books, card.Id);
            try { SyncMusic.Apply(card, book, SyncMusic.Compare(card, book, lists)); } finally { CardDisk.Step = null; }
            if (File.Exists(Path.Combine(other, "music/Big/big.flac"))) { Check(cut > 1, "no cut"); break; }
            long part = Directory.EnumerateFiles(Path.Combine(other, "_dsimusic/wifi"), "*.part").Sum(f => new FileInfo(f).Length);
            Check(part > before, $"cut {cut}: {part} after {before}");
            before = part;
        }
        Equal(big, Path.Combine(other, "music/Big/big.flac"), "resumed");
        // A damaged part is thrown away, never put together.
        Put(big, Song(98, 3_000_000));
        string sha = Convert.ToHexStringLower(SHA256.HashData(File.ReadAllBytes(big)).AsSpan(0, 8));
        Put(Path.Combine(other, $"_dsimusic/wifi/{sha}.part"), Song(5, 1000));
        Sync(other, books, lists, out var bad, out _);
        Check(bad is { Failed: 1, Why: CardError } && Below(other, "_dsimusic/wifi").Length == 0, "damaged part");
        Sync(other, books, lists, out bad, out _);
        Check(bad is { Failed: 0, Sent: 1 }, "from the start");
        Equal(big, Path.Combine(other, "music/Big/big.flac"), "again");
        Console.WriteLine($"PASS a sync cut at each of {steps} steps goes on without a half file or a lost one");
    }

    // A playlist that somebody made on the card, or changed there, is never lost.
    private static void Playlists()
    {
        string pc = Dir("lists pc"), card = NewCard("lists"), books = Dir("lists books"), list = Path.Combine(pc, "Favourites.m3u8"), there = Path.Combine(card, "music", "Favourites.m3u8");
        Put(Path.Combine(pc, "Album", "one.mp3"), Song(1)); Put(Path.Combine(pc, "Album", "two.mp3"), Song(2));
        File.WriteAllText(list, "Album/one.mp3\n");
        Put(there, "#EXTM3U\nmine/by hand.mp3\n"u8.ToArray());
        var lists = new[] { new SyncList { Path = list } };
        const string own = "#EXTM3U\nAlbum/one.mp3\n";
        string second = Path.Combine(card, "music", "Favourites (2).m3u8");
        for (int round = 0; round < 3; round++)
        {
            Sync(card, books, lists, out var r, out _);
            Check(r.Failed == 0 && File.ReadAllText(there) == "#EXTM3U\nmine/by hand.mp3\n" && File.ReadAllText(second) == own && Below(card, "music").Length == 3, $"round {round}: {string.Join(' ', Below(card, "music"))}");
        }
        // Its own one is written again, without a copy in the trash.
        File.WriteAllText(list, "Album/one.mp3\nAlbum/two.mp3\n");
        Sync(card, books, lists, out _, out _);
        Check(File.ReadAllText(second) == own + "Album/two.mp3\n" && Below(card, "_dsimusic/trash").Length == 0, "its own");
        // Without its book, or from another PC, the same list is found again and not written twice.
        string other = Dir("lists books of another one");
        Check(Sync(card, other, lists, out _, out _).Lists.Count == 0 && Below(card, "music").Length == 4, "found again");
        // Changed on the console, not here: that version stays.
        const string changed = "#EXTM3U\nAlbum/two.mp3\nAlbum/one.mp3\nmine/x.mp3\n";
        File.WriteAllText(second, changed);
        for (int round = 0; round < 2; round++)
            Check(Sync(card, books, lists, out _, out _).Empty && Sync(card, other, lists, out _, out _).Empty && File.ReadAllText(second) == changed, "changed there");
        // Changed here as well: both.
        File.WriteAllText(list, "Album/two.mp3\n");
        string third = Path.Combine(card, "music", "Favourites (3).m3u8");
        for (int round = 0; round < 3; round++)
        {
            Sync(card, books, lists, out _, out _);
            Sync(card, other, lists, out _, out _);
            Check(File.ReadAllText(second) == changed && File.ReadAllText(third) == "#EXTM3U\nAlbum/two.mp3\n" && Below(card, "music").Length == 5 && Below(card, "_dsimusic/trash").Length == 0, $"both {round}: {string.Join(' ', Below(card, "music"))}");
        }
        Console.WriteLine("PASS a playlist made or changed on the card keeps its name and its songs, that of the PC gets another name");
    }

    // Two PCs with a folder of the same name and "Remove" on, one card.
    private static void TwoPcs()
    {
        string card = NewCard("two");
        var a = (Root: Path.Combine(Dir("pc a"), "Album"), Books: Dir("books a"));
        var b = (Root: Path.Combine(Dir("pc b"), "Album"), Books: Dir("books b"));
        for (int i = 0; i < 6; i++) { Put(Path.Combine(a.Root, $"a{i}.mp3"), Song(100 + i)); Put(Path.Combine(b.Root, $"b{i}.mp3"), Song(200 + i)); }
        // The same name with other music
        Put(Path.Combine(a.Root, "same.mp3"), Song(300)); Put(Path.Combine(b.Root, "same.mp3"), Song(301));
        SyncList[] List(string root) => [new SyncList { Path = root, Remove = true }];
        Put(Path.Combine(card, "music/Album/by hand.mp3"), Song(400));
        Sync(card, a.Books, List(a.Root), out var r, out _);
        Check(r.Sent == 7, "the first PC");
        Sync(card, b.Books, List(b.Root), out r, out _);
        Check(r is { Sent: 7, Removed: 0 } && Directory.GetFiles(Path.Combine(card, "music/Album")).Length == 8 && Directory.GetFiles(Path.Combine(card, "music/Album (2)")).Length == 7, "the second has a folder of its own " + string.Join(' ', Below(card, "music")));
        for (int round = 0; round < 3; round++)
            foreach (var pc in new[] { a, b })
            {
                var plan = Sync(card, pc.Books, List(pc.Root), out r, out _);
                Check(plan.Empty && plan.Gone.Count == 0 && r is { Sent: 0, Removed: 0 }, $"round {round}: {r}");
            }
        Check(Below(card, "_dsimusic/trash").Length == 0 && Below(card, "music").Length == 15, "all there");
        Equal(Path.Combine(a.Root, "same.mp3"), Path.Combine(card, "music/Album/same.mp3"), "of the first");
        Equal(Path.Combine(b.Root, "same.mp3"), Path.Combine(card, "music/Album (2)/same.mp3"), "of the second");
        // Each one removes and changes only its own.
        File.Delete(Path.Combine(b.Root, "b0.mp3")); File.WriteAllBytes(Path.Combine(b.Root, "b1.mp3"), Song(500, 2700));
        Sync(card, b.Books, List(b.Root), out r, out _);
        Check(r is { Sent: 1, Removed: 1 } && Directory.GetFiles(Path.Combine(card, "music/Album")).Length == 8, $"its own {r}");
        // A PC that lost its book is another one, but knows its songs by their contents.
        var again = Sync(card, Dir("books a, new"), List(a.Root), out r, out _);
        Check(r is { Sent: 0, Removed: 0 } && again.Same == 7, $"new book {r} {again.Same}");
        // The file on the card, damaged: nobody owns anything, and nothing is removed.
        File.WriteAllBytes(Path.Combine(card, "_dsimusic/sync.dat"), Song(1));
        foreach (var pc in new[] { a, b }) { Sync(card, pc.Books, List(pc.Root), out r, out _); Check(r is { Sent: 0, Removed: 0, Failed: 0 }, $"damaged {r}"); }
        Console.WriteLine("PASS two PCs with a folder of the same name: each its own folder on the card, nothing removed or sent again in 3 rounds");
    }

    private static void Heard()
    {
        string root = NewCard("heard"), pc = Dir("heard pc"), songs = Dir("songs");
        var here = new HeardMonth(2026, 12);
        uint t = DrawerStore.Minutes(2026, 12, 3, 20, 0);
        for (int i = 0; i < 3; i++) here.Add(0x11, "music/a.mp3", 0, "A", "Artist", 200, t + (uint)i * 1500);
        here.Save(root);
        File.WriteAllText(Path.Combine(songs, "2026-12.tsv"), "#songs 1\n2026-12-04T10:00:00\t190\t200\tA\tArtist\tAlbum\n2026-12-04T11:00:00\t40\t0\tB side\t\t\n" +
            "2026-12-05T10:00:00\t190\t201\tA\tArtist\tAlbum\nbroken\n2026-11-05T10:00:00\t190\t201\tA\tArtist\tAlbum\n2026-12-06T10:00");
        for (int round = 0; round < 3; round++)
        {
            var card = new FolderCard(root);
            var months = SyncHeard.Merge(card, pc, songs, (title, artist, _) => title == "A" ? "music/a.mp3" : null);
            Check(months.Contains((2026, 12)), "month");
            var there = card.Month(2026, 12)!;
            var top = there.Most(5);
            Check(top.Count == 2 && top[0] is { Count: 5, Song.Title: "A" } && top[1] is { Count: 1, Song.Title: "B side" }, $"round {round}: {string.Join(", ", top.Select(x => $"{x.Song.Title} {x.Count}"))}");
            Check(top[0].Days == (1u << 2 | 1u << 3 | 1u << 4), $"days {top[0].Days:x}");
            Same(HeardMonth.Load(pc, 2026, 12)!.Text().Order().ToArray(), there.Text().Order().ToArray(), "both sides have the same");
            // Heard once more on the console, once more here: one more each.
        }
        File.AppendAllText(Path.Combine(songs, "2026-12.tsv"), "\n2026-12-09T10:00:00\t190\t201\tA\tArtist\tAlbum\n");
        SyncHeard.Merge(new FolderCard(root), pc, songs, (_, _, _) => null);
        Check(new FolderCard(root).Month(2026, 12)!.Most(1)[0].Count == 6, "one more");
        // A later version on the card is left alone.
        CardRecord.Write(Path.Combine(root, "_dsimusic/heard/2026-12.dat"), "#heard 2 2026-12\nx\n"u8.ToArray());
        SyncHeard.Merge(new FolderCard(root), pc, songs, (_, _, _) => null);
        Check(System.Text.Encoding.UTF8.GetString(CardRecord.Read(Path.Combine(root, "_dsimusic/heard/2026-12.dat"), 100)!) == "#heard 2 2026-12\nx\n", "later version");
        Console.WriteLine("PASS what was heard on both sides is counted once, however often it is merged");
    }

    // "Delete history" on the PC: its rows go from the card with the next merge
    // and do not come back, not even from a file written before the mark.
    private static void Forgotten()
    {
        const string november = "_dsimusic/heard/2026-11.dat", december = "_dsimusic/heard/2026-12.dat";
        const string heard = "#songs 1\n2026-12-04T10:00:00\t190\t200\tA\tArtist\tAlbum\n2026-12-04T11:00:00\t40\t0\tB side\t\t\n";
        uint t = DrawerStore.Minutes(2026, 12, 3, 20, 0);
        string pc = "", songs = "";
        string Card()
        {
            string root = NewCard("forgotten");
            foreach (int m in new[] { 11, 12 })
            {
                var own = new HeardMonth(2026, m);
                for (uint i = 0; i < 3; i++) own.Add(0x11, "music/a.mp3", 0, "A", "Artist", 200, DrawerStore.Minutes(2026, m, 3, 20, (int)i));
                own.Save(root);
            }
            pc = Dir("forgotten pc");
            songs = Dir("forgotten songs");
            File.WriteAllText(Path.Combine(songs, "2026-12.tsv"), heard);
            File.WriteAllText(Path.Combine(songs, "2026-11.tsv"), "#songs 1\n2026-11-04T10:00:00\t190\t200\tA\tArtist\tAlbum\n");
            Bring(root);
            return root;
        }
        void Bring(string root) => SyncHeard.Merge(new FolderCard(root), pc, songs, (title, _, _) => title == "A" ? "music/a.mp3" : null);
        // Who counted how often, on both sides the same.
        string Counts(string root, int month)
        {
            HeardMonth there = HeardMonth.Load(root, 2026, month)!, here = HeardMonth.Load(pc, 2026, month)!;
            Same(here.Text().Order().ToArray(), there.Text().Order().ToArray(), $"month {month} on both sides");
            uint me = HeardSwitch.Load(pc).Me;
            return string.Join(" ", there.Songs.GroupBy(s => s.Me == 0x11 ? "card" : s.Me == me ? "pc" : "old").OrderBy(g => g.Key).Select(g => $"{g.Key} {g.Sum(s => s.Count)}")) + $" gone {there.Gone.Count}";
        }

        string root = Card();
        Check(Counts(root, 12) == "card 3 pc 2 gone 0" && Counts(root, 11) == "card 3 pc 1 gone 0", "merged first");
        // The files of the card as every version before the mark wrote them.
        byte[][] before = [File.ReadAllBytes(Path.Combine(root, november)), File.ReadAllBytes(Path.Combine(root, december))];
        uint old = HeardSwitch.Load(pc).Me;
        foreach (string f in Directory.GetFiles(songs)) File.Delete(f);
        Check(SyncHeard.Forget(pc) && HeardSwitch.Load(pc).Me != old, "deleted here");
        Check(HeardMonth.Load(pc, 2026, 12) is { Songs: [{ Me: 0x11 }] } m && m.Gone.SetEquals([old]) && HeardMonth.Load(root, 2026, 12)!.Songs.Count == 3, "here at once, on the card later");
        Check(!SyncHeard.Forget(pc) && !SyncHeard.Forget(Dir("nothing yet")), "nothing to delete");
        File.WriteAllText(Path.Combine(songs, "2026-12.tsv"), "#songs 1\n2026-12-20T10:00:00\t190\t200\tA\tArtist\tAlbum\n");
        for (int round = 0; round < 3; round++)
        {
            Bring(root);
            Check(Counts(root, 12) == "card 3 pc 1 gone 1" && Counts(root, 11) == "card 3 gone 1", $"round {round}: {Counts(root, 12)}");
            Check(HeardMonth.Load(root, 2026, 12)!.Most(1)[0].Count == 4, "new songs count");
            // The second round finds the old files again, the third what the first left.
            if (round == 0) { File.WriteAllBytes(Path.Combine(root, november), before[0]); File.WriteAllBytes(Path.Combine(root, december), before[1]); }
        }
        var written = File.GetLastWriteTimeUtc(Path.Combine(root, december));
        byte[] now = File.ReadAllBytes(Path.Combine(root, december));
        Bring(root);
        Check(File.GetLastWriteTimeUtc(Path.Combine(root, december)) == written && File.ReadAllBytes(Path.Combine(root, december)).AsSpan().SequenceEqual(now), "nothing is written again");
        // A second card that has the old songs, and the settings of an earlier day with the old name.
        string other = NewCard("forgotten 2");
        Directory.CreateDirectory(Path.Combine(other, "_dsimusic/heard"));
        File.WriteAllBytes(Path.Combine(other, december), before[1]);
        Bring(other);
        Check(Counts(other, 12) == "card 3 pc 1 gone 1", "second card");
        pc = Dir("forgotten pc 2");
        new HeardSwitch(true, old).Save(pc);
        Bring(root);
        Check(HeardSwitch.Load(pc) is { On: true } s && s.Me != old && Counts(root, 12) == "card 3 old 1 pc 1 gone 1", "the old name is not used again " + Counts(root, 12));

        int steps = EveryCut(Card, _ => SyncHeard.Forget(pc), (root, cut) =>
        {
            Bring(root);
            Bring(root);
            Check(Counts(root, 12) is "card 3 pc 2 gone 0" or "card 3 pc 2 gone 1" && Counts(root, 11) == Counts(root, 12).Replace("pc 2", "pc 1"), $"cut {cut}: {Counts(root, 12)}, {Counts(root, 11)}");
        });
        Check(steps >= 10, $"steps {steps}");
        Console.WriteLine($"PASS history deleted on the PC goes from the card and stays away, new songs count, cut at each of {steps} steps");
    }
}
