using System.Text;
using DsiMusic.Desktop;

internal static partial class Program
{
    private static (SyncDrawer.Plan Plan, SyncDrawer.Result Result) Backup(string card, string books, string copy, bool toCard = false)
    {
        var used = new FolderCard(card);
        var book = SyncBook.Load(books, used.Id);
        Directory.CreateDirectory(copy);
        var plan = SyncDrawer.Compare(used, book, new DrawerStore(copy));
        return (plan, toCard ? SyncDrawer.ToCard(used, book, plan) : SyncDrawer.ToPc(used, book, plan));
    }
    private static void Page(string drawer, string file, string text, string title = "", string? words = null, uint date = 14_000_000)
    {
        string path = Path.Combine(drawer, file);
        Put(path, Encoding.UTF8.GetBytes(text));
        if (words != null) File.WriteAllText(Path.ChangeExtension(path, ".txt"), words);
        // A later day than anything the first copy saw
        File.SetLastWriteTime(path, new DateTime(2026, 12, 1).AddMinutes(text.Length + title.Length));
        var n = new Note { File = file, Kind = words != null ? NoteKind.Diary : NoteKind.Memo, Date = date, Title = title, Song = "music/a.mp3", Pin = 1, At = 1200 };
        if (!DrawerStore.Apart(n.Folder)) new DrawerStore(drawer).Merge(n.Folder, DrawerStore.Rewrite([], "", n), _ => true, _ => true);
    }
    // The pages of a drawer without the lists of the months and the trash
    private static string[] Pages(string drawer) => [.. Below(drawer, ".").Select(f => f.TrimStart('.', '/')).Where(f => !f.EndsWith("month.ini") && !f.StartsWith("Trash/"))];
    private static Note[] Thrown(string drawer) => [.. new DrawerStore(drawer).List(out _).Where(n => n.Trashed)];
    private static string Title(string drawer, string file) => new DrawerStore(drawer).Info(file).Title;

    private static void Drawer()
    {
        string card = NewCard("drawer card"), there = Path.Combine(card, "Drawer"), books = Dir("drawer books"), here = Path.Combine(Dir("drawer pc"), "Drawer");
        Page(there, "2026-12/1201-1000.txt", "one", "First");
        Page(there, "2026-12/1202-1000.png", "picture", "Second", "words");
        Page(there, "2026-11/1130-0900.txt", "older", "Third");
        Put(Path.Combine(there, "GIF/film.gif"), "gif"u8.ToArray());
        Put(Path.Combine(there, "Todo.txt"), "milk"u8.ToArray());
        Put(Path.Combine(there, "Trash/gone.txt"), "gone"u8.ToArray());
        var (plan, done) = Backup(card, books, here);
        Check(plan.ToPc == 5 && done is { Done: 5, Failed: 0, Twice: 0 }, $"first {plan.ToPc} {done}");
        foreach (string f in new[] { "2026-12/1201-1000.txt", "2026-12/1202-1000.png", "2026-12/1202-1000.txt", "2026-11/1130-0900.txt", "GIF/film.gif", "Todo.txt" })
            Equal(Path.Combine(there, f), Path.Combine(here, f), f);
        Check(!Directory.Exists(Path.Combine(here, "Trash")) && Title(here, "2026-12/1202-1000.png") == "Second" && Title(here, "2026-11/1130-0900.txt") == "Third", "entries");
        (plan, done) = Backup(card, books, here);
        Check(plan.Things.All(t => t.State == SyncDrawer.State.Same) && done.Done == 0, "nothing new");

        // Only what changed, on the side where it did.
        Page(there, "2026-12/1201-1000.txt", "one, longer", "First again");
        Page(there, "2026-12/1203-1000.txt", "new", "New");
        Page(here, "2026-11/1130-0900.txt", "older, changed here", "Third here");
        (plan, done) = Backup(card, books, here);
        Check(plan.ToPc == 2 && plan.ToCard == 1 && done.Done == 2, $"changes {plan.ToPc} {plan.ToCard}");
        Check(File.ReadAllText(Path.Combine(here, "2026-11/1130-0900.txt")) == "older, changed here" && Title(here, "2026-12/1201-1000.txt") == "First again", "untouched here");
        Check(Thrown(here) is [{ Title: "First", From: "2026-12/1201-1000.txt" } was] && File.ReadAllText(Path.Combine(here, was.File)) == "one", "the version before is in the trash of the copy");
        (plan, done) = Backup(card, books, here, true);
        Check(plan.ToCard == 1 && done.Done == 1 && File.ReadAllText(Path.Combine(there, "2026-11/1130-0900.txt")) == "older, changed here" && Title(there, "2026-11/1130-0900.txt") == "Third here", "back to the card");
        Check(Backup(card, books, here, true).Plan is { ToPc: 0, ToCard: 0 }, "both the same");
        Check(Thrown(there).Any(n => n is { Title: "Third", From: "2026-11/1130-0900.txt" }) && Below(card, "_dsimusic/trash").Length == 0, "and in the trash of the console");

        // Only a title: the entry goes, no second copy.
        Page(there, "2026-12/1203-1000.txt", "new", "A title");
        Page(here, "2026-12/1203-1000.txt", "new", "Another title");
        (plan, done) = Backup(card, books, here);
        Check(done is { Done: 1, Twice: 0 } && Title(here, "2026-12/1203-1000.txt") == "A title", "titles");

        // Both sides: both stay, the page with its words.
        Page(there, "2026-12/1202-1000.png", "painted there", "There", "words there");
        Page(here, "2026-12/1202-1000.png", "painted here!", "Here", "words here!");
        (plan, done) = Backup(card, books, here);
        Check(done is { Done: 1, Twice: 1 }, $"twice {done}");
        Check(File.ReadAllText(Path.Combine(here, "2026-12/1202-1000.png")) == "painted here!" && File.ReadAllText(Path.Combine(here, "2026-12/1202-1000-2.png")) == "painted there" &&
            File.ReadAllText(Path.Combine(here, "2026-12/1202-1000-2.txt")) == "words there" && Title(here, "2026-12/1202-1000-2.png") == "There" && Title(here, "2026-12/1202-1000.png") == "Here", "kept twice");
        Check(Backup(card, books, here).Plan is { ToPc: 0, ToCard: 0 }, "settled");
        // And once more on one side only: still nothing is overwritten.
        Page(there, "2026-12/1202-1000.png", "painted there, more", "There", "words there");
        (plan, done) = Backup(card, books, here, true);
        Check(done is { Done: 1, Twice: 1 } && File.ReadAllText(Path.Combine(there, "2026-12/1202-1000.png")) == "painted there, more" &&
            File.ReadAllText(Path.Combine(there, "2026-12/1202-1000-3.png")) == "painted here!", $"to the card {done} {string.Join(' ', Below(card, "Drawer"))}");
        Check(Backup(card, books, here).Plan is { ToPc: 0, ToCard: 0 }, "settled again");

        // Deleted on the console: the copy keeps it and gives it back when asked.
        File.Delete(Path.Combine(there, "2026-12/1201-1000.txt"));
        (plan, done) = Backup(card, books, here);
        Check(plan is { ToPc: 0, ToCard: 1 } && File.Exists(Path.Combine(here, "2026-12/1201-1000.txt")), "kept here");
        // An empty card gets everything.
        string fresh = NewCard("new card");
        (plan, done) = Backup(fresh, Dir("new books"), here, true);
        Check(done.Failed == 0 && Pages(Path.Combine(fresh, "Drawer")).SequenceEqual(Pages(here)) && Title(Path.Combine(fresh, "Drawer"), "2026-12/1202-1000-2.png") == "There", $"a new card {done}");
        Console.WriteLine("PASS drawer: only changes go, both sides changed keeps both with their entries, and back to a card");
    }

    // Cut at every step, in both directions. What was there before is whole somewhere all the time.
    private static void DrawerCuts(bool toCard)
    {
        string here = "", books = "";
        string To(string card) => toCard ? Path.Combine(card, "Drawer") : here;
        string From(string card) => toCard ? here : Path.Combine(card, "Drawer");
        int steps = EveryCut(() =>
        {
            string card = NewCard("drawer cut"), there = Path.Combine(card, "Drawer");
            here = Path.Combine(Dir("cut pc"), "Drawer");
            books = Dir("drawer cut books");
            Page(there, "2026-12/1202-1000.png", "picture", "Second", "words");
            Page(there, "2026-12/1203-1000.txt", "note", "Third");
            Backup(card, books, here);
            Page(From(card), "2026-12/1202-1000.png", "picture, changed", "Changed", "words, changed");
            Page(From(card), "2026-12/1204-1000.txt", "fourth", "Fourth");
            return card;
        }, card => { var r = Backup(card, books, here, toCard).Result; if (r.Why != null) throw r.Why; }, (card, cut) =>
        {
            string from = From(card), to = To(card);
            string Text(string file) => File.Exists(Path.Combine(to, file)) ? File.ReadAllText(Path.Combine(to, file)) : "";
            // The old page is in its place or in the trash, with its words and its entry.
            new DrawerStore(to).RecoverAll("Trash");
            var old = Thrown(to).FirstOrDefault(n => n.Name == "1202-1000.png");
            string page = old?.File ?? "2026-12/1202-1000.png";
            var entry = new DrawerStore(to).Info(page);
            Check(Text(page) == "picture" && entry is { Kind: NoteKind.Diary, Title: "Second", Pin: 1 }, $"cut {cut}: the old page: {page} {Text(page)} {entry.Title}");
            Check(Text(Path.ChangeExtension(page, ".txt")) == "words" || Text("2026-12/1202-1000.txt") == "words", $"cut {cut}: its words");
            Check(Text("2026-12/1202-1000.png") is "picture" or "picture, changed" or "" && Text("2026-12/1203-1000.txt") == "note", $"cut {cut}: the others");
            var (_, r) = Backup(card, books, here, toCard);
            Check(r is { Failed: 0, Twice: 0, Later: 0 }, $"cut {cut}: {r}");
            foreach (string f in new[] { "1202-1000.png", "1202-1000.txt", "1203-1000.txt", "1204-1000.txt" })
                Equal(Path.Combine(from, "2026-12", f), Path.Combine(to, "2026-12", f), $"cut {cut}: {f}");
            Check(Title(to, "2026-12/1202-1000.png") == "Changed" && Title(to, "2026-12/1204-1000.txt") == "Fourth", $"cut {cut}: entries");
            Check(Pages(to).Length == 4 && Below(to, "2026-12").Length == 5, $"cut {cut}: {string.Join(' ', Below(to, "."))}");
            Check(Thrown(to) is [{ Title: "Second", Kind: NoteKind.Diary } t] && File.Exists(Path.Combine(to, Path.ChangeExtension(t.File, ".txt"))), $"cut {cut}: {string.Join(' ', Below(to, "Trash"))}");
            Check(Backup(card, books, here).Plan is { ToPc: 0, ToCard: 0 }, $"cut {cut}: settled");
        });
        Check(steps > 14, $"steps {steps}");
        Console.WriteLine($"PASS {(toCard ? "bringing the drawer back" : "backing the drawer up")}, cut at each of {steps} steps: no page lost, none doubled, the old one in the trash");
    }

    // ---- What QA found -------------------------------------------------------------

    // An older or a damaged card, and somebody who writes at the same time.
    private static void Replaced()
    {
        string card = NewCard("replaced"), there = Path.Combine(card, "Drawer"), books = Dir("replaced books"), here = Path.Combine(Dir("replaced pc"), "Drawer");
        const string page = "2026-12/1201-1000.txt", picture = "2026-12/1202-1000.png";
        Page(there, page, "old text", "Old");
        Page(there, picture, "GOODPICTURE", "Drawn", "its words");
        Backup(card, books, here);
        string image = Dir("image of the card");
        foreach (string f in Below(card, ".")) { Put(Path.Combine(image, f), File.ReadAllBytes(Path.Combine(card, f))); File.SetLastWriteTime(Path.Combine(image, f), File.GetLastWriteTime(Path.Combine(card, f))); }
        Page(there, page, "a month of writing more", "New");
        Backup(card, books, here);
        // The card before that comes back, with a damaged picture: the PC has the only good copies.
        there = Path.Combine(image, "Drawer");
        File.WriteAllBytes(Path.Combine(there, picture), new byte[11]);
        var (plan, r) = Backup(image, books, here);
        Check(plan.Count(SyncDrawer.State.Card) == 2 && r is { Done: 2, Failed: 0 }, $"older card {r}");
        var store = new DrawerStore(here);
        var thrown = Thrown(here);
        var good = thrown.Single(n => n.Title == "New");
        var drawn = thrown.Single(n => n.Title == "Drawn");
        Check(File.ReadAllText(Path.Combine(here, good.File)) == "a month of writing more" && File.ReadAllText(Path.Combine(here, drawn.File)) == "GOODPICTURE", "both good ones are in the trash");
        // And come back in the way of all things in the trash, the picture with its words.
        string back = store.Restore(drawn.File);
        Check(back == "2026-12/1202-1000~2.png" && File.ReadAllText(Path.Combine(here, back)) == "GOODPICTURE" && File.ReadAllText(Path.Combine(here, "2026-12/1202-1000~2.txt")) == "its words" &&
            store.Info(back) is { Title: "Drawn", Kind: NoteKind.Diary, Pin: 1 }, "restored " + back);

        // Written here between the comparison and the copy.
        Page(there, page, "changed on the card", "Card");
        Page(there, "2026-12/1205-1000.txt", "another", "Fifth");
        var used = new FolderCard(image);
        var book = SyncBook.Load(books, used.Id);
        plan = SyncDrawer.Compare(used, book, store);
        Page(here, page, "written here meanwhile", "Here");
        r = SyncDrawer.ToPc(used, book, plan);
        Check(r is { Later: 1, Failed: 0 } && File.ReadAllText(Path.Combine(here, page)) == "written here meanwhile" && Title(here, page) == "Here" && File.Exists(Path.Combine(here, "2026-12/1205-1000.txt")), $"left for later {r}");
        r = Backup(image, books, here).Result;
        Check(r is { Twice: 1, Later: 0 } && File.ReadAllText(Path.Combine(here, page)) == "written here meanwhile" && File.ReadAllText(Path.Combine(here, "2026-12/1201-1000-2.txt")) == "changed on the card", $"both kept {r}");
        // The same the other way.
        plan = SyncDrawer.Compare(used, book = SyncBook.Load(books, used.Id), store);
        Page(here, picture, "from here", "Mine", "mine");
        plan = SyncDrawer.Compare(used, book, store);
        Page(there, picture, "drawn there meanwhile", "Theirs", "theirs");
        r = SyncDrawer.ToCard(used, book, plan);
        Check(r.Later == 1 && File.ReadAllText(Path.Combine(there, picture)) == "drawn there meanwhile" && Title(there, picture) == "Theirs", $"the card is left alone {r}");

        // Without any record of the last time nobody knows which one is newer.
        Page(there, "2026-10/1001-1000.txt", "card text", "t");
        Page(here, "2026-10/1001-1000.txt", "other text here", "t");
        r = Backup(image, Dir("no books"), here).Result;
        Check(r.Twice >= 1 && File.ReadAllText(Path.Combine(here, "2026-10/1001-1000.txt")) == "other text here" && File.ReadAllText(Path.Combine(here, "2026-10/1001-1000-2.txt")) == "card text", $"no record {r}");
        Console.WriteLine("PASS an older card, a damaged picture, writing at the same time: the good version stays or can be put back");
    }

    // The console went off between the two names of a save.
    private static void Unfinished()
    {
        string card = NewCard("unfinished"), there = Path.Combine(card, "Drawer"), books = Dir("unfinished books"), here = Path.Combine(Dir("unfinished pc"), "Drawer");
        const string page = "2026-12/1201-1000.txt";
        Page(there, page, "first", "t");
        Put(Path.Combine(there, "Todo.txt"), "[ ] milk\n"u8.ToArray());
        Backup(card, books, here);
        void Cut(string drawer, string file, string fresh)
        {
            File.Move(Path.Combine(drawer, file), Path.Combine(drawer, file + ".dsold"));
            File.WriteAllText(Path.Combine(drawer, file + ".dsnew"), fresh);
            File.SetLastWriteTime(Path.Combine(drawer, file + ".dsnew"), new DateTime(2026, 12, 2).AddMinutes(fresh.Length));
        }
        Cut(there, page, "the newest text");
        Cut(there, "Todo.txt", "[x] milk\n");
        string list = File.ReadAllText(Path.Combine(there, "2026-12/month.ini"));
        Cut(there, "2026-12/month.ini", list.Replace("title=t", "title=newest"));
        var (plan, r) = Backup(card, books, here, true);
        Check(r.Done == 0 && plan.Count(SyncDrawer.State.Card) == 2 && File.ReadAllText(Path.Combine(there, page)) == "the newest text" && File.ReadAllText(Path.Combine(there, "Todo.txt")) == "[x] milk\n" && Title(there, page) == "newest", $"on the card {r}");
        Check(!Below(card, "Drawer").Any(f => f.Contains(".ds")), "finished");
        r = Backup(card, books, here).Result;
        Check(r.Done == 2 && File.ReadAllText(Path.Combine(here, page)) == "the newest text" && Title(here, page) == "newest", $"and in the copy {r}");
        // The same in the copy of the PC.
        Cut(here, page, "written on the PC");
        (plan, r) = Backup(card, books, here);
        Check(r.Done == 0 && plan.Count(SyncDrawer.State.Pc) == 1 && File.ReadAllText(Path.Combine(here, page)) == "written on the PC", $"on the PC {r}");
        Console.WriteLine("PASS a save that was cut off between its two names is finished before anything is compared");
    }

    // A memo and its photo are one thing.
    private static void Photos()
    {
        string card = NewCard("photos"), there = Path.Combine(card, "Drawer"), books = Dir("photo books"), here = Path.Combine(Dir("photo pc"), "Drawer");
        void Photo(string drawer, string file, string text) => Put(Path.Combine(drawer, file), Encoding.UTF8.GetBytes(text));
        Page(there, "2026-12/1225-1000.txt", "memo", "M");
        Photo(there, "2026-12/1225-1000-p.jpg", "photo");
        Page(there, "2026-12/Trip.txt", "named", "N");
        Photo(there, "2026-12/Trip-p.jpg", "named photo");
        Photo(there, "2026-12/lone-p.jpg", "nobody's");
        var (plan, r) = Backup(card, books, here);
        Check(plan.Things.Count == 3 && r is { Done: 3, Failed: 0 } && Pages(here).Length == 5, $"three things {plan.Things.Count} {r}");
        // Only the photo is new on the card: the memo it replaces goes with its own photo.
        Photo(there, "2026-12/1225-1000-p.jpg", "photo, newer");
        r = Backup(card, books, here).Result;
        Check(r is { Done: 1 } && Thrown(here) is [{ Title: "M" } old] && File.ReadAllText(Path.Combine(here, "Trash", old.Name.Replace(".txt", "-p.jpg"))) == "photo" && File.ReadAllText(Path.Combine(here, "2026-12/1225-1000-p.jpg")) == "photo, newer", $"photo {r}");
        // Changed on both sides: the second copy has its own photo under its own name.
        Page(there, "2026-12/1225-1000.txt", "memo card", "M");
        Photo(there, "2026-12/1225-1000-p.jpg", "photo card");
        Page(here, "2026-12/1225-1000.txt", "memo here!", "M");
        Photo(here, "2026-12/1225-1000-p.jpg", "photo here!");
        r = Backup(card, books, here).Result;
        Check(r.Twice == 1 && File.ReadAllText(Path.Combine(here, "2026-12/1225-1000-2.txt")) == "memo card" && File.ReadAllText(Path.Combine(here, "2026-12/1225-1000-2-p.jpg")) == "photo card" &&
            File.ReadAllText(Path.Combine(here, "2026-12/1225-1000-p.jpg")) == "photo here!", $"twice {string.Join(' ', Pages(here))}");
        Check(Backup(card, books, here).Plan is { ToPc: 0, ToCard: 0 }, "settled");
        Console.WriteLine("PASS a memo and its photo: copied, replaced and kept twice together");
    }

    private static void Desk()
    {
        // here, there, the last time, both
        foreach (var (a, b, was, want) in new (string, string, string?, string)[]
        {
            ("milk\n", "milk\n", "milk\n", "milk\n"),
            ("milk\nbread\n", "milk\neggs\n", "milk\n", "milk\neggs\nbread\n"),
            ("[ ] milk\n[ ] tea\n", "[x] milk\n[ ] tea\n[ ] jam\n", "[ ] milk\n[ ] tea\n", "[x] milk\n[ ] tea\n[ ] jam\n"),
            ("[ ] tea\n", "[ ] milk\n[x] tea\n", "[ ] milk\n[ ] tea\n", "[x] tea\n"),         // removed here, done there
            ("a here\nb\n", "a there\nb\n", "a\nb\n", "a there\na here\nb\n"),                 // one line changed on both sides
            ("a\na\nb\n", "a\nb\n", "a\nb\n", "a\na\nb\n"),
            ("a\n", "b", null, "b\na\n"),                                                        // no last time: nothing leaves
            ("a\r\nb\r\n".Replace("\r\n", "\n"), "", "a\nb\n", "\n")
        })
        {
            string both = SyncDrawer.Join(a, b, was);
            Check(both == want, $"{a}|{b}|{was}: {both}");
        }
        string card = NewCard("desk"), there = Path.Combine(card, "Drawer"), books = Dir("desk books"), here = Path.Combine(Dir("desk pc"), "Drawer");
        string Text(string drawer, string file = "Todo.txt") => File.ReadAllText(Path.Combine(drawer, file));
        void Write(string drawer, string text, string file = "Todo.txt") { Put(Path.Combine(drawer, file), Encoding.UTF8.GetBytes(text)); File.SetLastWriteTime(Path.Combine(drawer, file), new DateTime(2026, 12, 1).AddMinutes(text.Length)); }
        Write(there, "[ ] milk\n[ ] tea\n");
        Write(there, "2026-12-25 Christmas\n", "Days.txt");
        Backup(card, books, here);
        Write(there, "[x] milk\n[ ] tea\n");
        Write(here, "\ufeff[ ] milk\r\n[ ] tea\r\n[ ] a stamp\r\n");
        var (plan, r) = Backup(card, books, here);
        Check(plan.Count(SyncDrawer.State.Both) == 1 && r is { Done: 1, Twice: 0, Failed: 0 } && Text(here) == "[x] milk\n[ ] tea\n[ ] a stamp\n" && Text(there) == "[x] milk\n[ ] tea\n", $"joined here {r} {Text(here)}");
        Check(Thrown(here) is [{ From: "/Drawer/Todo.txt" } old] && Text(here, old.File).Contains("a stamp") && new DrawerStore(here).Throw("Days.txt", 14_100_000) is { } days && new DrawerStore(here).Restore(days) == "Days.txt", "the list before is in the trash");
        // The console goes on writing; the new line of here is still a change of here.
        Write(there, "[x] milk\n[x] tea\n");
        (plan, r) = Backup(card, books, here, true);
        Check(r is { Done: 1, Failed: 0 } && Text(there) == "[x] milk\n[x] tea\n[ ] a stamp\n", $"joined there {r} {Text(there)}");
        r = Backup(card, books, here).Result;
        Check(r.Done == 1 && Text(here) == Text(there) && Backup(card, books, here).Plan is { ToPc: 0, ToCard: 0 }, $"the same list on both sides {r}");
        // Too long together for the console: both stay as they are, and it is said.
        Write(there, new string('a', 40_000) + "\n");
        Write(here, new string('b', 40_000) + "\n");
        r = Backup(card, books, here).Result;
        Check(r is { Failed: 1, Why: DrawerError } && Text(here)[0] == 'b' && Text(there)[0] == 'a', $"too long {r}");
        Console.WriteLine("PASS the lists of the desk: joined line by line, both ways, never cut");
    }

    // A month with many notes: its list is written once.
    private static void Month_()
    {
        const int many = 600;
        string card = NewCard("month"), there = Path.Combine(card, "Drawer"), books = Dir("month books"), here = Path.Combine(Dir("month pc"), "Drawer");
        Directory.CreateDirectory(Path.Combine(there, "2026-12"));
        var list = new StringBuilder();
        for (int i = 0; i < many; i++)
        {
            string f = $"12{i % 28 + 1:00}-{i / 60 % 24:00}{i % 60:00}-{i}.txt";
            File.WriteAllText(Path.Combine(there, "2026-12", f), "n" + i);
            list.Append($"[{f}]\nkind=memo\ndate=2026-12-01 10:00\ntitle=Title number {i} long enough\n\n");
        }
        File.WriteAllText(Path.Combine(there, "2026-12/month.ini"), list.ToString());
        int saves = 0;
        // Every save of a list begins with a new file beside it. The book of the sync has one as well.
        CardDisk.Step = s => { if (s == "create") saves++; };
        var watch = System.Diagnostics.Stopwatch.StartNew();
        try
        {
            var r = Backup(card, books, here).Result;
            long first = watch.ElapsedMilliseconds;
            Check(r is { Failed: 0, Done: many } && saves <= 4 && first < 40_000, $"{r} {saves} saves in {first} ms");
            Check(Title(here, "2026-12/1201-0000-0.txt") == "Title number 0 long enough" && new DrawerStore(here).List(out _).Count(n => n.Title.StartsWith("Title number")) == many, "all entries");
            string other = NewCard("other card");
            saves = 0;
            watch.Restart();
            r = Backup(other, Dir("other books"), here, true).Result;
            Check(r is { Failed: 0, Done: many } && saves <= many + 4 && watch.ElapsedMilliseconds < 40_000, $"back {r} {saves} saves in {watch.ElapsedMilliseconds} ms");
            Check(new DrawerStore(Path.Combine(other, "Drawer")).List(out _).Count(n => n.Title.StartsWith("Title number")) == many, "all entries there");
            Console.WriteLine($"PASS {many} notes in one month: backed up in {first} ms and brought back in {watch.ElapsedMilliseconds} ms, the list written once");
        }
        finally { CardDisk.Step = null; }
    }
}
