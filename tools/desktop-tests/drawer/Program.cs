using System.Buffers.Binary;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Text;
using DsiMusic.Desktop;

// DrawerTests WORK [SETS] [SAMPLES]
//   WORK     an empty folder for everything these tests write
//   SETS     drawers made and changed by the console's notes.c (notes_tool.c)
//   SAMPLES  drawers written by the player itself in an emulator
internal static class Program
{
    private static string work = "";
    private static int made;
    private static void Check(bool ok, string what) { if (!ok) throw new InvalidOperationException(what); }
    private static readonly uint Now = DrawerStore.Minutes(2026, 12, 24, 8, 0);

    private static string Dir(string name)
    {
        string d = Path.Combine(work, $"{Interlocked.Increment(ref made):000} {name}");
        Directory.CreateDirectory(d);
        return d;
    }
    private static string Put(string root, string file, string text) => Put(root, file, Encoding.UTF8.GetBytes(text));
    private static string Put(string root, string file, byte[] data)
    {
        string path = Path.Combine(root, file.Replace('/', '\\'));
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllBytes(path, data);
        return path;
    }
    private static void CopyTree(string from, string to)
    {
        Directory.CreateDirectory(to);
        foreach (string d in Directory.EnumerateDirectories(from, "*", SearchOption.AllDirectories)) Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, d)));
        foreach (string f in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories)) File.Copy(f, Path.Combine(to, Path.GetRelativePath(from, f)));
    }
    private static SortedDictionary<string, string> Tree(string root)
    {
        var all = new SortedDictionary<string, string>(StringComparer.Ordinal);
        foreach (string f in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
            all[Path.GetRelativePath(root, f).Replace('\\', '/')] = Convert.ToHexString(File.ReadAllBytes(f));
        return all;
    }
    private static void Same(string a, string b, string what)
    {
        var x = Tree(a); var y = Tree(b);
        foreach (var k in x.Keys.Union(y.Keys))
            if (!x.TryGetValue(k, out var p) || !y.TryGetValue(k, out var q) || p != q)
                throw new InvalidOperationException($"{what}: {k}\n--- console\n{Show(x, k)}\n--- PC\n{Show(y, k)}");
        static string Show(SortedDictionary<string, string> t, string k) => t.TryGetValue(k, out var v) ? Encoding.UTF8.GetString(Convert.FromHexString(v)) : "(none)";
    }
    // Any refusal but a crash.
    private static bool Refused(Action a)
    {
        try { a(); return false; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return true; }
    }

    // ---- The console's own code ---------------------------------------------

    private static void Console_(string sets)
    {
        int ops = 0, notes = 0, count = 0;
        // Every set has a folder of its own.
        Parallel.ForEach(Directory.EnumerateDirectories(sets), new ParallelOptions { MaxDegreeOfParallelism = 4 }, set =>
        {
            Interlocked.Increment(ref count);
            string root = Dir("set");
            CopyTree(Path.Combine(set, "start"), root);
            var store = new DrawerStore(Path.Combine(root, "Drawer"));
            string name = Path.GetFileName(set);
            foreach (string line in File.ReadLines(Path.Combine(set, "ops.txt")))
            {
                var p = line.Split('|');
                bool ok = !Refused(() => { if (p[0] == "throw") store.Throw(p[1], uint.Parse(p[2])); else store.Restore(p[1]); });
                Check(ok == (p[3] == "1"), $"Set {name}: {line} gave {ok}");
                Interlocked.Increment(ref ops);
            }
            Same(Path.Combine(set, "end"), root, "Set " + name);
            var wanted = File.ReadAllLines(Path.Combine(set, "list.txt"));
            var list = store.List(out int bad).Where(n => n.Kind is not (NoteKind.Tape or NoteKind.Stamp)).ToList();
            Check(bad == 0 && list.Count == wanted.Length, $"Set {name}: {list.Count} notes, console {wanted.Length}");
            string Line(Note n) => $"{n.File}|{(int)n.Kind}|{n.Pin}|{n.Color}|{n.Weather}|{n.Date}|{n.Gone}|{n.At}|{n.Length}|{n.Song}|{n.Title}|{n.Artist}|{n.From}";
            var mine = list.Select(Line).Order(StringComparer.Ordinal).ToArray();
            var theirs = wanted.Order(StringComparer.Ordinal).ToArray();
            for (int i = 0; i < mine.Length; i++) Check(mine[i] == theirs[i], $"Set {name}:\nPC      {mine[i]}\nconsole {theirs[i]}");
            // One note read alone says the same.
            foreach (var n in list)
            {
                var one = store.Info(n.File);
                Check(Line(one) == Line(n), "Alone: " + n.File);
            }
            for (int i = 1; i < list.Count; i++)
                Check(!list[i - 1].Trashed || list[i].Trashed, "Trash last");
            Interlocked.Add(ref notes, list.Count);
        });
        Check(count > 0, "No sets");
        Console.WriteLine($"PASS {count} drawers changed by the console's notes.c and by the PC: {ops} moves, every file the same byte for byte, {notes} notes read alike");
    }

    private static void Samples(string samples)
    {
        int notes = 0, tapes = 0;
        foreach (string sample in Directory.EnumerateDirectories(samples))
        {
            string root = Dir("sample"), name = Path.GetFileName(sample);
            CopyTree(sample, root);
            var before = Tree(root);
            var store = new DrawerStore(DrawerStore.Find(root)!);
            foreach (var n in store.List(out _))
            {
                notes++;
                NoteWords.Fill(store, n);
                string path = store.Full(n.File);
                var raw = File.ReadAllBytes(path);
                switch (n.Kind)
                {
                    case NoteKind.Memo or NoteKind.Sticky when path.EndsWith(".txt"):
                        Check(n.Head!.Length > 0 && NoteText.Read(raw) is { Safe: true }, name + " text");
                        break;
                    case NoteKind.Paint or NoteKind.Photo or NoteKind.Diary or NoteKind.Sticky or NoteKind.Stamp:
                        using (var picture = NotePicture.Load(raw)) Check(picture != null, name + " picture");
                        using (var small = NotePicture.Thumb(path)) Check(small is { Width: 48, Height: <= 36 }, name + " thumb");
                        if (n.Kind == NoteKind.Diary) Check(n.Words!.Length > 0 && n.Head!.Length > 0, name + " diary words");
                        break;
                    case NoteKind.Flip:
                        using (var film = NoteFilm.Open(raw)) Check(film is { Count: > 1, Loops: true } && film.Size == new Size(256, 192) && film.Total > 0, name + " film " + n.File);
                        break;
                    case NoteKind.Voice:
                        var sound = NoteSound.Read(path);
                        Check(sound is { Seconds: > .1 } && sound.Peaks.Max() > 0, name + " sound " + sound?.Seconds);
                        break;
                    case NoteKind.Tape:
                        var tape = TapeList.Read(raw);
                        Check(tape is { Songs.Count: > 0 }, name + " tape");
                        if (tape!.Title.Length > 0)
                        {
                            tapes++;
                            Check(TapeList.WithTitle(raw, tape.Title).AsSpan().SequenceEqual(raw), "The same title changes nothing: " + n.File);
                            var other = TapeList.Read(TapeList.WithTitle(raw, "새 제목"))!;
                            Check(other.Title == "새 제목" && other.Songs.SequenceEqual(tape.Songs) && other.Split == tape.Split && other.Date == tape.Date, "Title only: " + n.File);
                        }
                        break;
                }
            }
            var after = Tree(root);
            Check(before.SequenceEqual(after), name + ": reading changed something");
        }
        var t = TapeList.Read(File.ReadAllBytes(Path.Combine(samples, "tape3/Drawer/Mixtapes/For Minji.m3u8")))!;
        Check(t is { Title: "For Minji", Kind: "C60", Color: 2, Date: "Minji", Split: 3, Songs.Count: 4 } && t.Songs[2] is { Title: "가로등이 켜질 때", Seconds: 1500 }, "Tape fields");
        Check(notes > 20 && tapes > 5, "Samples " + notes);
        var made = new DrawerStore(Path.Combine(samples, "film", "Drawer")).List(out _).Single();
        Check(made is { File: "GIF/20261223-211455.gif", Kind: NoteKind.Flip } && made.Date == DrawerStore.Minutes(2026, 12, 23, 21, 14), "Film of a drawing");
        // It has many colours and pictures that only hold what changed.
        using (var film = NoteFilm.Open(File.ReadAllBytes(Path.Combine(samples, "film", "Drawer", "GIF", "20261223-211455.gif")))!)
        {
            Check(film.Count == 41 && film.Total == 500 + 39 * 100 + 3000, $"Film {film.Count} {film.Total}");
            string path = Path.Combine(samples, "film", "Drawer", "GIF", "20261223-211455.gif");
            using (var first = NotePicture.Thumb(path)!) using (var done = NotePicture.Thumb(path, true)!)
                Check(Enumerable.Range(0, 48).All(x => first.GetPixel(x, 18).ToArgb() == Color.White.ToArgb()) && Enumerable.Range(0, 48).Any(x => done.GetPixel(x, 18).B < 128), "Small picture of the finished drawing");
            Check(((Bitmap)film.Show(0)).GetPixel(216, 84).ToArgb() == Color.White.ToArgb(), "First picture");
            var last = (Bitmap)film.Show(40);
            Check(last.GetPixel(216, 84) == Color.FromArgb(20, 109, 193) && last.GetPixel(218, 96) == Color.FromArgb(254, 7, 3) && last.GetPixel(128, 96).ToArgb() == Color.White.ToArgb(), "Last picture");
        }
        Console.WriteLine($"PASS {notes} notes and tapes written by the player: text, pictures, films, recordings, tapes; reading changes nothing");
    }

    // ---- Names and places ---------------------------------------------------

    private static void Names()
    {
        string root = Dir("names"), drawer = Path.Combine(root, "card", "Drawer");
        Put(drawer, "2026-12/1223-2114.txt", "안녕");
        string secret = Put(root, "outside/secret.txt", "mine");
        Put(root, "card/Music/a.mp3", "song");
        var store = new DrawerStore(drawer);
        foreach (string bad in new[] { "../outside/secret.txt", "2026-12/../../../outside/secret.txt", "2026-12/..", "2026-12/.", "2026-12/", "/2026-12/a.txt", "2026-12\\1223-2114.txt",
                     "..\\..\\outside\\secret.txt", secret, "C:/Windows/win.ini", "\\\\server\\share\\a.txt", "2026-12/a:b.txt", "2026-12/a.txt::$DATA", "2026-12/con.txt", "2026-12/NUL", "2026-12/COM1.txt",
                     "2026-12/a.txt.", "2026-12/a.txt ", "2026-12/a\0b.txt", "2026-12/a\nb.txt", "2026-12/a*.txt", "2026-12/a?.txt", "Music/a.mp3", "2026-1/a.txt", "2026-12/x/y.txt", "", "/", "a.txt",
                     "2026-12/\ud800.txt", "2026-12/" + new string('a', 300) + ".txt", "２０２６-12/a.txt" })
        {
            Check(Refused(() => store.Full(bad)), "Full took " + bad);
            foreach (var act in new Action[] { () => store.Throw(bad, Now), () => store.Restore(bad), () => store.Rename(bad, "x"), () => store.Write(bad, [], "x") })
                Check(Refused(act), "Done to " + bad);
        }
        foreach (string bad in new[] { "", " ", "..", "a/b", "a\\b", "..\\x", "a:b", "nul", "CON.old", "x?", ".hidden", "tab\tx", new string('가', 30), "x.dsnew\0" })
            Check(Refused(() => store.Rename("2026-12/1223-2114.txt", bad)), "Renamed to " + bad);
        // The list may name anything; only names of files that are here count.
        string wild = "[../../outside/secret.txt]\nkind=memo\n[..]\n[1223-2114.txt]\nkind=memo\n[C:\\Windows\\win.ini]\nkind=diary\n";
        Put(drawer, "2026-12/month.ini", wild);
        Check(store.List(out _).Count == 1, "Only files that are here");
        // Where a thing in the trash wants to go back to.
        int i = 0;
        foreach (string from in new[] { "/outside/x.txt", "/../outside/x.txt", "/Drawer/../../outside/x.txt", "/Drawer/2026-12/../../../x.txt", "/Drawer/Trash/x.txt", "/Drawer/Other/x.txt", "/Music/a.mp3", "/Drawer/Mixtapes/con.m3u8", "/Drawer/Mixtapes/a:b" })
        {
            string f = $"Trash/x{++i}.txt";
            Put(drawer, f, "t");
            Put(drawer, "Trash/month.ini", $"[x{i}.txt]\nkind=file\nfrom={from}\n");
            Check(Refused(() => store.Restore(f)) && File.Exists(store.Full(f)), "Restored to " + from);
        }
        foreach (string from in new[] { "../../outside/x.txt", "2026-12/../../x.txt", "C:/x.txt", "2026-12/a/b.txt", "", "Music/x.txt", "2026-12/con.txt" })
        {
            string f = $"Trash/x{++i}.txt";
            Put(drawer, f, "t" + i);
            Put(drawer, "Trash/month.ini", $"[x{i}.txt]\nkind=memo\nfrom={from}\n");
            string to = store.Restore(f);
            Check(to.StartsWith("undated/") || to.StartsWith("2026-12/"), from + " went to " + to);
            Check(File.ReadAllText(store.Full(to)) == "t" + i, "Contents");
        }
        Check(File.ReadAllText(secret) == "mine" && Directory.GetFileSystemEntries(root).Length == 2 && Directory.GetFileSystemEntries(Path.Combine(root, "outside")).Length == 1 &&
            Directory.GetFileSystemEntries(Path.Combine(root, "card")).Length == 2, "Something outside changed");
        // The song of a note and the songs of a tape are only looked up on the card.
        string? On(string song, bool tape) => store.OnCard(song, tape) is { } p ? Path.GetRelativePath(root, Path.GetFullPath(p)).Replace('\\', '/') : null;
        Check(On("Music/a.mp3", false) == "card/Music/a.mp3" && On("sd:/Music/a.mp3", true) == "card/Music/a.mp3" && On("/Music/a.mp3", true) == "card/Music/a.mp3" &&
            On("../../Music/a.mp3", true) == "card/Music/a.mp3" && On("..\\..\\Music\\a.mp3", true) == "card/Music/a.mp3" && On("../2026-12/v.wav", true) == "card/Drawer/2026-12/v.wav", "Songs on the card");
        foreach (string bad in new[] { "../../../outside/secret.txt", "../secret.txt", "..", "", ".", "sd:/../outside/secret.txt", "fat:/Music/../../outside/secret.txt", "C:/Windows/win.ini", "C:\\Windows\\win.ini",
                     "Music/nul", "http://example.org/a.mp3", "Music/a.mp3::$DATA", "Music/a\0b.mp3" })
            Check(On(bad, false) == null && (bad is "../secret.txt" or ".." or "" or "." || On(bad, true) == null), "A song outside: " + bad);
        // A folder that is a link to another place.
        string link = Path.Combine(drawer, "2026-11");
        using (var p = Process.Start(new ProcessStartInfo("cmd.exe", $"/c mklink /J \"{link}\" \"{Path.Combine(root, "outside")}\"") { CreateNoWindow = true, RedirectStandardOutput = true })!) p.WaitForExit();
        Check(Directory.Exists(link) && File.Exists(Path.Combine(link, "secret.txt")), "No link made");
        Check(Refused(() => store.Full("2026-11/secret.txt")) && Refused(() => store.Throw("2026-11/secret.txt", Now)) && !store.List(out _).Any(n => n.File.StartsWith("2026-11")), "Link followed");
        string to2 = Dir("linked backup");
        var (copy, files) = DrawerCopy.BackUp(store, to2, new DateTime(2026, 12, 24, 8, 0, 0));
        Check(files > 0 && !Directory.EnumerateFiles(copy, "secret*", SearchOption.AllDirectories).Any(), "Link backed up");
        Directory.Delete(link);
        // Random names never leave the folder.
        var rnd = new Random(5);
        string letters = "./\\:ab 가-~*\0C";
        var outside = Tree(Path.Combine(root, "outside"));
        for (int k = 0; k < 20_000; k++)
        {
            string s = new(Enumerable.Range(0, rnd.Next(14)).Select(_ => letters[rnd.Next(letters.Length)]).ToArray());
            if (rnd.Next(2) == 0) s = "2026-12/" + s;
            try
            {
                string full = Path.GetFullPath(store.Full(s));
                Check(Path.GetDirectoryName(Path.GetDirectoryName(full)) == store.Root, "Out: " + s);
            }
            catch (IOException) { }
        }
        Check(Tree(Path.Combine(root, "outside")).SequenceEqual(outside), "Outside changed");
        Console.WriteLine("PASS names: 34 paths, 14 new names, 16 places in the trash, a linked folder and 20,000 random names stay inside");
    }

    private static void BadLists()
    {
        string drawer = Path.Combine(Dir("lists"), "Drawer");
        for (int i = 0; i < 5; i++) Put(drawer, $"2026-12/1223-21{i:00}.txt", "note " + i);
        var store = new DrawerStore(drawer);
        string ini = Path.Combine(drawer, "2026-12", "month.ini");
        // Too large for the console: files are listed, nothing is written over it.
        File.WriteAllBytes(ini, new byte[DrawerStore.IniLimit + 1]);
        Check(store.List(out int bad).Count == 5 && bad == 0, "Files without their list");
        Check(Refused(() => store.Throw("2026-12/1223-2100.txt", Now)) && File.Exists(Path.Combine(drawer, "2026-12", "1223-2100.txt")) && new FileInfo(ini).Length == DrawerStore.IniLimit + 1, "A large list");
        // A folder in its place.
        File.Delete(ini);
        Directory.CreateDirectory(ini);
        Check(store.List(out bad).Count == 5, "A folder for a list");
        Directory.Delete(ini);
        // Long lines, many sections, noise.
        var rnd = new Random(3);
        File.WriteAllText(ini, string.Concat(Enumerable.Repeat("[a]\n", 60_000)));
        Check(store.List(out bad).Count == 5, "60,000 sections");
        File.WriteAllText(ini, "[1223-2100.txt]\nsong=" + new string('가', 80_000) + "\ntitle=" + new string('나', 80) + "\ndate=9999-99-99 99:99\ncolor=99999999999999999999\nat=-1\nlen=1e9\nkind=\npin=xyz\nweather=\n");
        var n = store.List(out bad).First(v => v.File.EndsWith("2100.txt"));
        Check(Encoding.UTF8.GetByteCount(n.Song) == 255 && n.Title.Length == 31 && n.Color < 8 && n.Kind == NoteKind.Memo && n.Date == DrawerStore.Minutes(2026, 12, 23, 21, 0), "Limits of fields");
        string letters = "[]=\n\r;# abc.txt가\ufeff\0kindate2026-:";
        for (int k = 0; k < 3000; k++)
        {
            var noise = new byte[rnd.Next(400)];
            if (k % 2 == 0) rnd.NextBytes(noise);
            else noise = Encoding.UTF8.GetBytes(new string(Enumerable.Range(0, rnd.Next(300)).Select(_ => letters[rnd.Next(letters.Length)]).ToArray()));
            File.WriteAllBytes(ini, noise);
            var list = store.List(out bad);
            Check(list.Count == 5, "Noise " + k);
            if (k % 50 != 0) continue;
            string to = store.Throw("2026-12/1223-2103.txt", Now);
            Check(store.Info(to).From == "2026-12/1223-2103.txt" && store.Restore(to) == "2026-12/1223-2103.txt", "Move with noise");
        }
        // An interrupted write: read, not repaired; the next write repairs it.
        File.Delete(ini);
        File.WriteAllText(ini + ".dsold", "[1223-2101.txt]\ncolor=3\n");
        File.WriteAllText(ini + ".dsnew", "[1223-2101.txt]\ncolor=4\n");
        Check(store.List(out bad).First(v => v.File.EndsWith("2101.txt")).Color == 4 && !File.Exists(ini) && File.Exists(ini + ".dsold"), "A cut write is read");
        store.Throw("2026-12/1223-2102.txt", Now);
        Check(File.ReadAllText(ini) == "[1223-2101.txt]\ncolor=4\n" && !File.Exists(ini + ".dsold") && !File.Exists(ini + ".dsnew"), "and repaired by the next");
        Console.WriteLine("PASS damaged month.ini: too large, a folder, 60,000 sections, long values, 3,000 random files, a cut write");
    }

    // ---- Text ---------------------------------------------------------------

    private static void Text()
    {
        string drawer = Path.Combine(Dir("text"), "Drawer");
        var store = new DrawerStore(drawer);
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        var korean = Encoding.GetEncoding(949);
        string body = "첫 줄\n[ ] 우유 사기\n\n끝";
        foreach (bool crlf in new[] { false, true })
            foreach (var (form, bytes) in new (string, Func<string, byte[]>)[] {
                         ("utf8", s => new UTF8Encoding(false).GetBytes(s)), ("mark", s => [.. "\ufeff"u8, .. Encoding.UTF8.GetBytes(s)]),
                         ("little", s => [0xff, 0xfe, .. Encoding.Unicode.GetBytes(s)]), ("big", s => [0xfe, 0xff, .. Encoding.BigEndianUnicode.GetBytes(s)]), ("korean", s => korean.GetBytes(s)) })
            {
                string end = crlf ? "\r\n" : "\n";
                byte[] before = bytes(body.Replace("\n", end));
                string file = $"2026-12/{form}{crlf}.txt", path = Put(drawer, file, before);
                var t = NoteText.Read(before)!;
                Check(t.Text == body && t.Safe && t.Crlf == crlf, "Read " + file);
                byte[] after = store.Write(file, before, "둘째 줄\r\n끝이다\n");
                Check(after.AsSpan().SequenceEqual(bytes("둘째 줄\n끝이다\n".Replace("\n", end))) && File.ReadAllBytes(path).AsSpan().SequenceEqual(after), "Form kept " + file);
                Check(Directory.GetFiles(Path.GetDirectoryName(path)!, "*.ds*").Length == 0, "Nothing left over");
                Check(Refused(() => store.Write(file, before, "again")), "Changed meanwhile");
            }
        // A letter CP949 does not have.
        byte[] old = korean.GetBytes("메모");
        Put(drawer, "2026-12/k.txt", old);
        var now = store.Write("2026-12/k.txt", old, "메모 ☃ 🎵");
        Check(NoteText.Read(now) is { Safe: true, Text: "메모 ☃ 🎵", Form: NoteText.Forms.Mark }, "Letters out of CP949");
        // Files that would not come back the same are not written.
        foreach (byte[] odd in new byte[][] { "a\r\nb\nc"u8.ToArray(), "a\rb"u8.ToArray(), [0xff, 0xfe, 0x41], [0x41, 0, 0x42], [0xc3, 0x28, 0xff] })
        {
            string file = $"2026-12/odd{odd.Length}{odd[1]}.txt", path = Put(drawer, file, odd);
            Check(Refused(() => store.Write(file, odd, "x")) && File.ReadAllBytes(path).AsSpan().SequenceEqual(odd), "Odd text written");
        }
        byte[] one = "1"u8.ToArray();
        string only = Put(drawer, "2026-12/one.txt", one);
        Check(Refused(() => store.Write("2026-12/one.txt", one, "")) && Refused(() => store.Write("2026-12/one.txt", one, new string('가', 22_000))), "Empty or too long");
        // Write-protected, or open in another program.
        File.SetAttributes(only, FileAttributes.ReadOnly);
        Check(Refused(() => store.Write("2026-12/one.txt", one, "2")) && File.ReadAllText(only) == "1" && Directory.GetFiles(Path.GetDirectoryName(only)!, "*.ds*").Length == 0, "Read-only");
        File.SetAttributes(only, FileAttributes.Normal);
        using (new FileStream(only, FileMode.Open, FileAccess.Read, FileShare.Read))
            Check(Refused(() => store.Write("2026-12/one.txt", one, "2")), "Open elsewhere");
        Check(File.ReadAllText(only) == "1" && Directory.GetFiles(Path.GetDirectoryName(only)!, "*.ds*").Length == 0, "Left as it was");
        Check(File.ReadAllText(Put(drawer, "2026-12/one.txt", "1")) == "1" && store.Write("2026-12/one.txt", one, "2").Length == 1, "Then it works");
        // First lines, as on the console.
        foreach (var (text, head) in new[] { ("\n\n  제목\n둘", "제목"), ("[ ] 우유\n[x] 빵", "우유"), ("[x] ", ""), ("[a] b", "[a] b"), ("", ""), (new string('가', 500), new string('가', 160)) })
            Check(NoteWords.First(text) == head, "Head of " + text);
        Console.WriteLine("PASS text: five encodings with both line ends, letters out of CP949, odd files refused, read-only and open files");
    }

    // ---- Moves, renames, times ----------------------------------------------

    private static void Moves()
    {
        string card = Dir("moves"), drawer = Path.Combine(card, "Drawer");
        Put(drawer, "2026-12/1223-2114.png", "P"); Put(drawer, "2026-12/1223-2114.txt", "words");
        Put(drawer, "2026-12/month.ini", "[1223-2114.png]\nkind=diary\ndate=2026-12-23 21:14\nweather=2\n");
        Put(drawer, "2026-12/1224-0900.txt", "loose");
        Put(drawer, "Mixtapes/여름.m3u8", "\ufeff#EXTM3U\r\n#PLAYLIST:여름\r\n#DSI-TAPE:kind=C60,side=A,color=1,date=x\r\n../../Music/a.mp3\r\n");
        Put(drawer, "Stickers/stamp-001.png", "s");
        var store = new DrawerStore(drawer);
        Check(store.Rename("2026-12/1223-2114.png", "바다 그림") == "2026-12/바다 그림.png" && File.ReadAllText(store.Full("2026-12/바다 그림.txt")) == "words", "Diary renamed with its words");
        var n = store.Info("2026-12/바다 그림.png");
        Check(n is { Kind: NoteKind.Diary, Weather: 2 } && n.Date == DrawerStore.Minutes(2026, 12, 23, 21, 14), "Entry follows");
        Check(!File.ReadAllText(Path.Combine(drawer, "2026-12", "month.ini")).Contains("1223-2114"), "Old entry gone");
        // The date was only in the name.
        Check(store.Rename("2026-12/1224-0900.txt", "장보기.txt") == "2026-12/장보기.txt" && store.Info("2026-12/장보기.txt").Date == DrawerStore.Minutes(2026, 12, 24, 9, 0), "Date kept");
        Check(Refused(() => store.Rename("2026-12/장보기.txt", "바다 그림")), "One name for two things");
        Check(store.Rename("2026-12/장보기.txt", "장보기") == "2026-12/장보기.txt", "No change");
        Check(store.Rename("Stickers/stamp-001.png", "별") == "Stickers/별.png" && Refused(() => store.Rename("Stickers/별.png", new string('별', 15))), "Stamp");
        Check(store.Rename("Mixtapes/여름.m3u8", "겨울") == "Mixtapes/겨울.m3u8" && !File.Exists(Path.Combine(drawer, "Mixtapes", "여름.m3u8")), "Tape file");
        Check(File.ReadAllText(store.Full("Mixtapes/겨울.m3u8")) == "#EXTM3U\r\n#PLAYLIST:겨울\r\n#DSI-TAPE:kind=C60,side=A,color=1,date=x\r\n../../Music/a.mp3\r\n", "Tape title");
        // Letters that only differ in case.
        Put(drawer, "2026-12/abc.txt", "x");
        Check(store.Rename("2026-12/abc.txt", "ABC") == "2026-12/ABC.txt" && Directory.GetFiles(Path.Combine(drawer, "2026-12"), "abc.txt").Single().EndsWith("ABC.txt"), "Case only");
        // Same names in the trash get ~2.
        for (int i = 0; i < 3; i++) { Put(drawer, "2026-12/a.txt", "a" + i); store.Throw("2026-12/a.txt", Now); }
        Check(File.Exists(Path.Combine(drawer, "Trash", "a~3.txt")) && store.Restore("Trash/a~2.txt") == "2026-12/a.txt" && File.ReadAllText(store.Full("2026-12/a.txt")) == "a1", "Names in the trash");
        string tape = store.Throw("Mixtapes/겨울.m3u8", Now);
        Check(store.Info(tape).From == "/Drawer/Mixtapes/겨울.m3u8" && store.Restore(tape) == "Mixtapes/겨울.m3u8", "Tape and back");
        // How a drawing was made: no list there either.
        Put(drawer, "GIF/20261223-211455.gif", "g"); Put(drawer, "GIF/notes.txt", "not listed");
        Check(store.List(out _).Count(v => v.Folder == "GIF") == 1 && store.Rename("GIF/20261223-211455.gif", "바다") == "GIF/바다.gif" && !File.Exists(Path.Combine(drawer, "GIF", "month.ini")), "Film renamed");
        string film = store.Throw("GIF/바다.gif", Now);
        Check(film == "Trash/바다.gif" && store.Info(film).From == "/Drawer/GIF/바다.gif" && store.Restore(film) == "GIF/바다.gif" && !File.Exists(Path.Combine(drawer, "GIF", "month.ini")), "Film and back");
        // More than thirty: the PC throws nothing away.
        for (int i = 0; i < 40; i++) { Put(drawer, $"2026-12/m{i}.txt", "x"); store.Throw($"2026-12/m{i}.txt", Now + (uint)i); }
        Check(store.List(out _).Count(v => v.Trashed) >= 40, "Forty in the trash");
        // A diary whose words are held by another program: both stay.
        using (new FileStream(store.Full("2026-12/바다 그림.txt"), FileMode.Open, FileAccess.Read, FileShare.Read))
            Check(Refused(() => store.Throw("2026-12/바다 그림.png", Now)), "Moved half");
        Check(File.Exists(store.Full("2026-12/바다 그림.png")) && File.Exists(store.Full("2026-12/바다 그림.txt")) && store.Info("2026-12/바다 그림.png").Kind == NoteKind.Diary, "Both or none");
        Console.WriteLine("PASS renames and the trash: second files, dates, tapes, stamps, case, taken names, a locked half");
    }

    private static void Gone()
    {
        string card = Dir("gone"), drawer = Path.Combine(card, "Drawer"), away = card + " away";
        for (int i = 0; i < 20; i++) Put(drawer, $"2026-12/1223-21{i:00}.txt", "x");
        Put(drawer, "Trash/t.txt", "t");
        var store = new DrawerStore(drawer);
        string back = DrawerCopy.BackUp(store, Dir("gone backup"), new DateTime(2026, 12, 24)).Folder;
        var plan = DrawerCopy.Compare(new DrawerStore(back), store);
        byte[] x = "x"u8.ToArray();
        Directory.Move(card, away);
        string target = Dir("gone target"), png = Put(Dir("png"), "a.png", Png(8, 8));
        int k = 0;
        foreach (var act in new Action[] { () => store.List(out _), () => store.Throw("2026-12/1223-2100.txt", Now), () => store.Restore("Trash/t.txt"), () => store.Rename("2026-12/1223-2100.txt", "y"),
                     () => store.Write("2026-12/1223-2100.txt", x, "y"), () => DrawerCopy.BackUp(store, target, DateTime.Now), () => DrawerCopy.Out(store, [new Note { File = "2026-12/1223-2100.txt" }], target, false),
                     () => DrawerCopy.Apply(plan, true), () => DrawerCopy.Compare(store, new DrawerStore(back)), () => DrawerCopy.AddStamps(store, [png]) })
        {
            Check(Refused(act), "Worked without a card: " + k);
            k++;
        }
        Check(!Directory.Exists(card) && Directory.GetFileSystemEntries(target).Length == 0, "A folder was made in place of the card");
        // It goes while a backup runs: nothing half is left.
        Directory.Move(away, card);
        int seen = 0;
        var stop = new CancellationTokenSource();
        var report = new Now_<(int Done, int All)>(p => { if (++seen == 5) File.Move(Path.Combine(drawer, "2026-12", "1223-2110.txt"), Path.Combine(drawer, "2026-12", "gone")); });
        Check(Refused(() => DrawerCopy.BackUp(store, target, DateTime.Now, report)) && Directory.GetFileSystemEntries(target).Length == 0, "Half a backup stays");
        File.Move(Path.Combine(drawer, "2026-12", "gone"), Path.Combine(drawer, "2026-12", "1223-2110.txt"));
        try { DrawerCopy.BackUp(store, target, DateTime.Now, new Now_<(int Done, int All)>(_ => stop.Cancel()), stop.Token); Check(false, "Not stopped"); }
        catch (OperationCanceledException) { }
        Check(Directory.GetFileSystemEntries(target).Length == 0 && store.List(out _).Count == 21, "Stopped and tidy");
        Console.WriteLine("PASS a card that disappears: ten actions refused, no folder made in its place, a cut or stopped backup leaves nothing");
    }
    private sealed class Now_<T>(Action<T> act) : IProgress<T> { public void Report(T value) => act(value); }

    // ---- Copies -------------------------------------------------------------

    private static void Copies()
    {
        string card = Dir("copies"), drawer = Path.Combine(card, "Drawer"), target = Dir("copies pc");
        Put(drawer, "2026-12/1223-2114.png", Png(20, 30)); Put(drawer, "2026-12/1223-2114.txt", "글");
        Put(drawer, "2026-12/month.ini", "[1223-2114.png]\nkind=diary\ndate=2026-12-23 21:14\n[1223-2115.wav]\nkind=voice\n[장보기.txt]\nkind=memo\ndate=2026-12-22 10:00\n");
        Put(drawer, "2026-12/1223-2115.wav", "RIFF"); Put(drawer, "2026-12/장보기.txt", "우유");
        Put(drawer, "undated/0001.txt", "언제");
        Put(drawer, "Mixtapes/여름.m3u8", "#EXTM3U\r\n#PLAYLIST:여름\r\n#EXTINF:3,a\r\n../../Music/a.mp3\r\n../../Music/없음.mp3\r\n");
        Put(drawer, "Todo.txt", "할 일"); Put(drawer, "GIF/20261223-211455.gif", "g");
        var store = new DrawerStore(drawer);
        var notes = store.List(out _);
        var files = DrawerCopy.Out(store, notes, target, false, s => s.EndsWith("a.mp3") ? @"D:\노래\a.mp3" : null).Select(f => Path.GetFileName(f)!).Order(StringComparer.Ordinal).ToArray();
        Check(files.SequenceEqual(new[] { "0001.txt", "2026-12-23 2114 그림일기.png", "2026-12-23 2114 그림일기.txt", "2026-12-23 2115 녹음.wav", "20261223-211455.gif", "여름.m3u8", "장보기.txt" }.Order(StringComparer.Ordinal)), string.Join(", ", files));
        Check(File.ReadAllText(Path.Combine(target, "여름.m3u8")) == "#EXTM3U\r\n#PLAYLIST:여름\r\n#EXTINF:3,a\r\nD:\\노래\\a.mp3\r\n../../Music/없음.mp3\r\n", "Songs of a tape");
        Check(File.GetLastWriteTime(Path.Combine(target, "2026-12-23 2114 그림일기.txt")) == new DateTime(2026, 12, 23, 21, 14, 0), "Time of the note");
        Check(DrawerCopy.Out(store, notes.Where(n => n.Kind == NoteKind.Diary).ToArray(), target, true).Select(f => Path.GetFileName(f)!).SequenceEqual(["2026-12-23 2114 Diary.png", "2026-12-23 2114 Diary.txt"]), "English names");
        Check(DrawerCopy.Out(store, notes.Where(n => n.Kind == NoteKind.Diary).ToArray(), target, false).All(f => f.Contains("그림일기 (2).")), "Nothing is overwritten");
        Check(Refused(() => DrawerCopy.Out(store, notes, drawer, false)) && Refused(() => DrawerCopy.Out(store, notes, Path.Combine(drawer, "2026-12"), false)) && Refused(() => DrawerCopy.BackUp(store, drawer, DateTime.Now)), "Into the drawer itself");
        // Backup and restore.
        var before = Tree(drawer);
        var day = new DateTime(2026, 12, 24, 7, 5, 0);
        var (backup, count) = DrawerCopy.BackUp(store, target, day);
        Check(Path.GetFileName(backup) == "Drawer 2026-12-24 0705" && count == before.Count && Tree(backup).SequenceEqual(before), "Whole and the same");
        Check(Path.GetFileName(DrawerCopy.BackUp(store, target, day).Folder) == "Drawer 2026-12-24 0705 (2)", "A second one");
        Check(DrawerStore.Find(backup) == backup && DrawerStore.Find(card) == drawer && DrawerStore.Find(drawer) == drawer && DrawerStore.Find(target) == null && DrawerStore.Find(Path.Combine(card, "none")) == null, "Finding a drawer");
        var saved = new DrawerStore(backup);
        var plan = DrawerCopy.Compare(saved, store);
        Check(plan.Missing.Count == 0 && plan.Changed.Count == 0 && plan.Same == 7, $"Nothing to do {plan.Same}");
        // Lost, changed, and new things on the card.
        File.Delete(store.Full("2026-12/1223-2114.png")); File.Delete(store.Full("2026-12/1223-2114.txt")); File.Delete(store.Full("Mixtapes/여름.m3u8")); File.Delete(store.Full("Todo.txt")); File.Delete(store.Full("GIF/20261223-211455.gif"));
        byte[] milk = File.ReadAllBytes(store.Full("2026-12/장보기.txt"));
        store.Write("2026-12/장보기.txt", milk, "우유와 빵");
        File.SetLastWriteTime(store.Full("2026-12/장보기.txt"), DateTime.Now.AddHours(1));
        Put(drawer, "2026-12/1224-0800.txt", "새 메모");
        File.WriteAllText(Path.Combine(drawer, "2026-12", "month.ini"), "; mine\n[1224-0800.txt]\nkind=memo\ncolor=1\n\n[장보기.txt]\nkind=memo\ndate=2026-12-22 10:00\ntitle=새 노래\n");
        plan = DrawerCopy.Compare(saved, store);
        Check(plan is { Missing.Count: 4, Changed.Count: 1, Newer: 1, Same: 2 }, $"{plan.Missing.Count} {plan.Changed.Count} {plan.Newer} {plan.Same}");
        Check(DrawerCopy.Apply(plan, false) is { Done: 4, Failed: 0 } && File.ReadAllText(store.Full("GIF/20261223-211455.gif")) == "g" && !File.Exists(Path.Combine(drawer, "GIF", "month.ini")) && File.ReadAllText(store.Full("2026-12/장보기.txt")) == "우유와 빵", "Newer files stay");
        var n = store.Info("2026-12/1223-2114.png");
        Check(n.Kind == NoteKind.Diary && store.Info("2026-12/1224-0800.txt").Color == 1 && store.Info("2026-12/장보기.txt").Title == "새 노래" && File.ReadAllText(Path.Combine(drawer, "2026-12", "month.ini")).StartsWith("; mine"), "Lists are joined");
        Check(File.ReadAllText(store.Full("Todo.txt")) == "할 일" && File.GetLastWriteTimeUtc(store.Full("2026-12/1223-2114.png")) == File.GetLastWriteTimeUtc(saved.Full("2026-12/1223-2114.png")), "Loose lists and times");
        plan = DrawerCopy.Compare(saved, store);
        Check(plan is { Missing.Count: 0, Changed.Count: 1 } && DrawerCopy.Apply(plan, true) is { Done: 1, Failed: 0 } && File.ReadAllText(store.Full("2026-12/장보기.txt")) == "우유" && store.Info("2026-12/장보기.txt").Title == "", "Then replaced when asked");
        // What was there is in the trash with all that was known about it.
        var was = store.List(out _).Single(v => v.Trashed);
        Check(was.From == "2026-12/장보기.txt" && was.Title == "새 노래" && File.ReadAllText(store.Full(was.File)) == "우유와 빵", "Replaced into the trash");
        Check(File.ReadAllText(store.Full("2026-12/1224-0800.txt")) == "새 메모", "New things stay");
        // A protected file fails alone.
        File.Delete(store.Full("undated/0001.txt"));
        File.WriteAllText(store.Full("2026-12/장보기.txt"), "잠긴 글");
        File.SetAttributes(store.Full("2026-12/장보기.txt"), FileAttributes.ReadOnly);
        plan = DrawerCopy.Compare(saved, store);
        Check(DrawerCopy.Apply(plan, true) is { Done: 1, Failed: 1, Why: not null } && File.ReadAllText(store.Full("2026-12/장보기.txt")) == "잠긴 글" && File.Exists(store.Full("undated/0001.txt")), "One fails, the other is restored");
        File.SetAttributes(store.Full("2026-12/장보기.txt"), FileAttributes.Normal);
        Check(Refused(() => DrawerCopy.Compare(store, store)), "Itself");
        // Something appears between the question and the answer.
        File.Delete(store.Full("undated/0001.txt"));
        plan = DrawerCopy.Compare(saved, store);
        Put(drawer, "undated/0001.txt", "그사이");
        Check(DrawerCopy.Apply(plan, false).Failed == 1 && File.ReadAllText(store.Full("undated/0001.txt")) == "그사이", "Never over a file nobody asked about");
        Console.WriteLine("PASS copies to the PC, backup, comparison and restore: newer files, joined lists, protected files, late changes");
    }

    // A memo and its photo are one thing, whatever is done with it.
    private static void Together()
    {
        string card = Dir("together"), drawer = Path.Combine(card, "Drawer"), target = Dir("together pc");
        string Read(string file) => File.Exists(Path.Combine(drawer, file)) ? File.ReadAllText(Path.Combine(drawer, file)) : "";
        void Memo(string file, string text, string photo) { Put(drawer, file, text); Put(drawer, file.Replace(".txt", "-p.jpg"), photo); }
        Memo("2026-12/1225-1000.txt", "글", "사진");
        Memo("2026-12/여행.txt", "둘째", "사진 둘");
        Put(drawer, "2026-12/lone-p.jpg", "alone"); Put(drawer, "2026-12/1225-1001.png", "x");
        Put(drawer, "2026-12/month.ini", "[1225-1000.txt]\nkind=memo\ndate=2026-12-25 10:00\ntitle=트리\n[여행.txt]\nkind=memo\n");
        var store = new DrawerStore(drawer);
        var notes = store.List(out _);
        Check(notes.Select(n => n.Name).Order(StringComparer.Ordinal).SequenceEqual(["1225-1000.txt", "1225-1001.png", "lone-p.jpg", "여행.txt"]), "One line for a memo and its photo: " + string.Join(' ', notes.Select(n => n.Name)));
        Check(DrawerCopy.Out(store, notes.Where(n => n.Kind == NoteKind.Memo).ToArray(), target, false).Select(f => Path.GetFileName(f)!).Order(StringComparer.Ordinal)
            .SequenceEqual(["2026-12-25 1000 메모-p.jpg", "2026-12-25 1000 메모.txt", "여행-p.jpg", "여행.txt"]), "Copied together");
        string named = store.Rename("2026-12/1225-1000.txt", "성탄");
        Check(named == "2026-12/성탄.txt" && Read(named) == "글" && Read("2026-12/성탄-p.jpg") == "사진" && Read("2026-12/1225-1000-p.jpg") == "" && store.Info(named).Title == "트리", "Renamed together");
        Check(Refused(() => store.Rename(named, "여행")) && Read(named) == "글", "A name that is taken");
        string gone = store.Throw(named, Now);
        Check(Read(gone) == "글" && Read("Trash/성탄-p.jpg") == "사진" && Read("2026-12/성탄-p.jpg") == "", "Thrown away together");
        // A memo of the same name was made meanwhile.
        Memo("2026-12/성탄.txt", "새 글", "새 사진");
        string back = store.Restore(gone);
        Check(back == "2026-12/성탄~2.txt" && Read(back) == "글" && Read("2026-12/성탄~2-p.jpg") == "사진" && Read("2026-12/성탄-p.jpg") == "새 사진" && store.Info(back).Title == "트리", "Back together " + back);
        // A backup and its restore: another photo alone makes another memo, and the one before is kept whole.
        string saved = DrawerCopy.BackUp(store, target, new DateTime(2026, 12, 26)).Folder;
        Put(drawer, "2026-12/성탄~2-p.jpg", "다른 사진");
        var plan = DrawerCopy.Compare(new DrawerStore(saved), store);
        Check(plan is { Missing.Count: 0, Changed: [{ Names.Length: 2 }], Same: 4 }, $"{plan.Changed.Count} {plan.Same}");
        Check(DrawerCopy.Apply(plan, true) is { Done: 1, Failed: 0 } && Read("2026-12/성탄~2.txt") == "글" && Read("2026-12/성탄~2-p.jpg") == "사진" && store.Info("2026-12/성탄~2.txt").Title == "트리", "Restored together");
        var was = store.List(out _).Single(n => n.Trashed);
        Check(was.Title == "트리" && Read(was.File) == "글" && Read(was.File.Replace(".txt", "-p.jpg")) == "다른 사진", "The one before is in the trash, whole");
        // A save that was cut off between its two names: it is in the backup, and it is not older than the backup.
        File.Move(store.Full("2026-12/여행.txt"), store.Full("2026-12/여행.txt.dsold"));
        Put(drawer, "2026-12/여행.txt.dsnew", "가장 새 글");
        plan = DrawerCopy.Compare(new DrawerStore(saved), store);
        Check(plan is { Missing.Count: 0, Changed.Count: 1 } && Read("2026-12/여행.txt") == "가장 새 글", "Finished first");
        File.Move(store.Full("2026-12/여행.txt"), store.Full("2026-12/여행.txt.dsnew"));
        saved = DrawerCopy.BackUp(store, target, new DateTime(2026, 12, 27)).Folder;
        Check(File.ReadAllText(Path.Combine(saved, "2026-12", "여행.txt")) == "가장 새 글", "In the backup");
        // Cut off between a page and its photo, on the way to the trash: the photo follows.
        store.Throw("2026-12/여행.txt", Now);
        File.Move(store.Full("Trash/여행-p.jpg"), store.Full("2026-12/여행-p.jpg"));
        store.RecoverAll("");
        Check(Read("Trash/여행-p.jpg") == "사진 둘" && Read("2026-12/여행-p.jpg") == "", "The photo follows");
        // The lists of the desk go and come as well.
        Put(drawer, "Todo.txt", "[ ] 우유\n");
        gone = store.Throw("Todo.txt", Now);
        Check(store.Info(gone).From == "/Drawer/Todo.txt" && Read("Todo.txt") == "" && store.Restore(gone) == "Todo.txt" && Read("Todo.txt") == "[ ] 우유\n", "A list of the desk");
        Console.WriteLine("PASS a memo and its photo: listed, copied, renamed, thrown away, put back, backed up and restored as one; cut saves finished first");
    }

    private static void Long()
    {
        string deep = Dir("long");
        while (deep.Length < 330) deep = Path.Combine(deep, "아주 긴 폴더 이름 " + deep.Length);
        string drawer = Path.Combine(deep, "Drawer");
        Put(drawer, "2026-12/1223-2114.txt", "긴 길");
        Put(drawer, "2026-12/" + new string('가', 80) + ".txt", "이름이 긴 메모");
        Put(drawer, "2026-12/😀 é ß 漢字.txt", "x");
        var store = new DrawerStore(drawer);
        Check(store.List(out _).Count == 3, "Listed");
        string to = store.Throw("2026-12/" + new string('가', 80) + ".txt", Now);
        Check(Encoding.UTF8.GetByteCount(to) < DrawerStore.NotePath && to.EndsWith("가.txt") && store.Info(to).From.Length > 80, "Cut to the console's length: " + to);
        Check(store.Restore(to).StartsWith("2026-12/가"), "Back");
        Check(store.Rename("2026-12/😀 é ß 漢字.txt", "e\u0301 ☃") == "2026-12/é ☃.txt", "Composed letters");
        string back = DrawerCopy.BackUp(store, deep, DateTime.Now).Folder;
        Check(DrawerCopy.Compare(new DrawerStore(back), store).Same == 3, "Backup beside it");
        Console.WriteLine($"PASS Unicode names and a drawer {drawer.Length} letters deep");
    }

    private static void Many()
    {
        string drawer = Path.Combine(Dir("many"), "Drawer");
        for (int m = 1; m <= 8; m++)
        {
            var ini = new StringBuilder();
            for (int i = 0; i < 250; i++)
            {
                string name = $"{m:00}{1 + i % 28:00}-{i / 28:00}{i % 60:00}.txt";
                Put(drawer, $"2025-{m:00}/{name}", $"[ ] 메모 {m} {i}\n두 번째 줄\n");
                ini.Append($"[{name}]\nkind=memo\ndate=2025-{m:00}-{1 + i % 28:00} {i / 28:00}:{i % 60:00}\npin=song\nsong=Music/{i}.mp3\ntitle=노래 {i}\nartist=누구\nlen={100 + i}\n\n");
            }
            Put(drawer, $"2025-{m:00}/month.ini", ini.ToString());
        }
        var store = new DrawerStore(drawer);
        var times = new List<double>();
        List<Note> list = [];
        for (int k = 0; k < 5; k++)
        {
            var t = Stopwatch.StartNew();
            list = store.List(out _);
            times.Add(t.Elapsed.TotalMilliseconds);
        }
        Check(list.Count == 2000 && times.Max() < 1000, "2,000 memos in " + times.Max());
        var words = Stopwatch.StartNew();
        foreach (var n in list) NoteWords.Fill(store, n);
        double w = words.Elapsed.TotalMilliseconds;
        Check(list[0].Head!.StartsWith("메모 8") && list.All(n => n.Words!.Contains("두 번째")), "Words");
        var find = Stopwatch.StartNew();
        int hits = list.Count(n => n.Words!.Contains("메모 3 7", StringComparison.OrdinalIgnoreCase));
        double f = find.Elapsed.TotalMilliseconds;
        Check(hits == 11, "Found " + hits);
        var bak = Stopwatch.StartNew();
        string back = DrawerCopy.BackUp(store, Dir("many backup"), DateTime.Now).Folder;
        double b = bak.Elapsed.TotalMilliseconds;
        Console.WriteLine($"PASS 2,000 memos: list {times.Min():0}-{times.Max():0} ms, all texts {w:0} ms, one search {f:0} ms, backup {b:0} ms");
    }

    // ---- Pictures and sound ---------------------------------------------------

    private static byte[] Png(int w, int h, Func<int, int, Color>? at = null)
    {
        using var b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) b.SetPixel(x, y, at?.Invoke(x, y) ?? Color.FromArgb(255, x * 255 / w, y * 255 / h, 90));
        using var s = new MemoryStream();
        b.Save(s, ImageFormat.Png);
        return s.ToArray();
    }

    private static void Stamps_()
    {
        string card = Dir("stamps"), drawer = Path.Combine(card, "Drawer"), pc = Dir("stamps pc");
        Directory.CreateDirectory(Path.Combine(drawer, "2026-12"));
        var store = new DrawerStore(drawer);
        string big = Put(pc, "큰 그림.png", Png(400, 200, (x, y) => x < 200 ? Color.Red : Color.FromArgb(40, 0, 0, 255))), small = Put(pc, "작은.png", Png(20, 12));
        string clear = Put(pc, "clear.png", Png(9, 9, (_, _) => Color.Empty)), jpg = Put(pc, "not.png", "JFIF not a picture"), wide = Put(pc, "wide.png", Png(3000, 2));
        var (files, why) = DrawerCopy.AddStamps(store, [big, small, clear, jpg, wide]);
        Check(files.SequenceEqual(["Stickers/stamp-001.png", "Stickers/stamp-002.png", "Stickers/stamp-003.png"]) && why != null, string.Join(", ", files));
        using (var p = NotePicture.Load(File.ReadAllBytes(store.Full(files[0])))!)
            Check(p.Size == new Size(64, 32) && p.GetPixel(4, 4).ToArgb() == Color.Red.ToArgb() && p.GetPixel(60, 20).A == 0, "Made small, clear or solid");
        using (var p = NotePicture.Load(File.ReadAllBytes(store.Full(files[1])))!) Check(p.Size == new Size(20, 12), "Small ones stay");
        var raw = File.ReadAllBytes(store.Full(files[0]));
        // What the console reads: eight bits, not interlaced.
        Check(raw[24] == 8 && raw[25] is 0 or 2 or 3 or 4 or 6 && raw[28] == 0, "Form of the PNG");
        Put(drawer, "Stickers/stamp-041.png", raw); Put(drawer, "Stickers/stamp-99999999999.png", raw); Put(drawer, "Stickers/별.png", raw); Put(drawer, "Stickers/" + new string('x', 48) + ".png", raw);
        Check(DrawerCopy.AddStamps(store, [small]).Files.Single() == "Stickers/stamp-042.png", "After the highest number");
        Check(store.List(out _).Count(n => n.Kind == NoteKind.Stamp) == 7, "Names the console takes");
        for (int i = 0; i < 260; i++) Put(drawer, $"Stickers/f{i}.png", raw);
        Check(DrawerCopy.AddStamps(store, [small]) is { Files.Count: 0, Why: DrawerError }, "Room for 256");
        Console.WriteLine("PASS stamps: size, clear pixels, form, numbers, limit, files that are no pictures");
    }

    private static byte[] Wave(int rate, int seconds)
    {
        int n = rate * seconds;
        var b = new byte[44 + 2 * n];
        "RIFF"u8.CopyTo(b); BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(4), b.Length - 8); "WAVEfmt "u8.CopyTo(b.AsSpan(8));
        BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(16), 16); b[20] = 1; b[22] = 1;
        BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(24), rate); BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(28), rate * 2); b[32] = 2; b[34] = 16;
        "data"u8.CopyTo(b.AsSpan(36)); BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(40), 2 * n);
        for (int i = 0; i < n; i++) BinaryPrimitives.WriteInt16LittleEndian(b.AsSpan(44 + 2 * i), (short)(i < n / 2 ? 0 : 16000 * Math.Sin(i * .1)));
        return b;
    }

    private static void Media(string? samples)
    {
        string pc = Dir("media"), wav = Put(pc, "a.wav", Wave(16000, 2));
        var s = NoteSound.Read(wav)!;
        Check(Math.Abs(s.Seconds - 2) < .001 && s.Peaks[20] == 0 && s.Peaks[200] is >= 60 and <= 63, $"PCM {s.Seconds} {s.Peaks[200]}");
        // Damaged files: an answer or none, never an exception, and in time.
        var seeds = new List<(string End, byte[] Data)> { (".png", Png(50, 40)), (".wav", Wave(8000, 1)) };
        if (samples != null)
            foreach (string f in new[] { "diary/Drawer/2026-12/1223-2114.png", "flip3/Drawer/2026-12/1223-2114.gif", "film/Drawer/GIF/20261223-211455.gif", "voice/Drawer/2026-12/1223-2114.wav", "tape3/Drawer/Mixtapes/For Minji.m3u8" })
                seeds.Add((Path.GetExtension(f), File.ReadAllBytes(Path.Combine(samples, f))));
        var rnd = new Random(11);
        int tried = 0, read = 0;
        var clock = Stopwatch.StartNew();
        foreach (var (end, data) in seeds)
            for (int k = 0; k < 220; k++)
            {
                var bad = (byte[])data.Clone();
                int hurt = 1 + rnd.Next(8);
                for (int i = 0; i < hurt; i++) bad[rnd.Next(k % 2 == 0 ? Math.Min(bad.Length, 100) : bad.Length)] = (byte)rnd.Next(256);
                if (k % 5 == 0) bad = bad[..rnd.Next(bad.Length)];
                string path = Put(pc, "bad" + end, bad);
                tried++;
                if (end == ".wav") { if (NoteSound.Read(path) is { } a) { read++; Check(a.Seconds > 0 && a.Peaks.Length == NoteSound.Columns, "Sound"); } }
                else if (end == ".m3u8") { if (TapeList.Read(bad) is { } t) { read++; Check(t.Split >= 0 && t.Split <= t.Songs.Count && t.Color is >= 0 and < 4, "Tape"); } TapeList.WithTitle(bad, "x"); }
                else
                {
                    using (var p = NotePicture.Load(bad)) if (p != null) read++;
                    using (var p = NotePicture.Thumb(path)) { }
                    if (end == ".gif") using (NotePicture.Thumb(path, true)) using (var film = NoteFilm.Open(bad)) if (film != null) for (int i = 0; i < Math.Min(film.Count, 6); i++) film.Show(i);
                }
            }
        // Sizes that only exist in the header.
        var huge = Png(4, 4);
        BinaryPrimitives.WriteInt32BigEndian(huge.AsSpan(16), 100_000); BinaryPrimitives.WriteInt32BigEndian(huge.AsSpan(20), 100_000);
        Check(NotePicture.Load(huge) == null && NotePicture.Load([]) == null && NotePicture.Load("GIF89a"u8.ToArray()) == null, "Huge and tiny");
        BinaryPrimitives.WriteInt32BigEndian(huge.AsSpan(16), -5);
        Check(NotePicture.Load(huge) == null, "Negative");
        Check(TapeList.Read(Encoding.UTF8.GetBytes(string.Concat(Enumerable.Repeat("a.mp3\n", 70_000)))) == null && TapeList.Read([0xff, 0xfe, 0x61, 0]) == null, "Tapes over the limit");
        Console.WriteLine($"PASS sound and pictures: {tried} damaged files in {clock.Elapsed.TotalSeconds:0.0} s, {read} still readable, none crashed");
    }

    // ---- Everything at random ----------------------------------------------------

    private static void Chaos()
    {
        string root = Dir("chaos"), card = Path.Combine(root, "card"), drawer = Path.Combine(card, "Drawer"), pc = Path.Combine(root, "pc");
        Directory.CreateDirectory(pc);
        Put(card, "Music/a.mp3", "song"); Put(card, "_dsimusic/config.ini", "x"); Put(card, "Drawer.txt", "beside");
        Directory.CreateDirectory(drawer);
        var store = new DrawerStore(drawer);
        var rnd = new Random(21);
        // Every note has other contents, so that a lost one is noticed.
        var alive = new HashSet<string>();
        int number = 0, done = 0, refused = 0;
        string[] names = ["장보기", "a", "A", "1223-2114", "b.c", "../x", "con", "긴 이름 " + new string('가', 20)];
        for (int step = 0; step < 4000; step++)
        {
            var list = store.List(out _);
            if (list.Count < 6 || rnd.Next(5) == 0)
            {
                string end = new[] { ".txt", ".png", ".gif", ".wav" }[rnd.Next(4)], month = new[] { "2026-12", "2026-11", "undated" }[rnd.Next(3)], stem = $"{rnd.Next(1, 13):00}{rnd.Next(1, 28):00}-{rnd.Next(24):00}{rnd.Next(60):00}";
                if (Directory.Exists(Path.Combine(drawer, month)) && Directory.GetFiles(Path.Combine(drawer, month), stem + ".*").Length > 0) continue;
                string text = "note " + ++number;
                Put(drawer, $"{month}/{stem}{end}", text);
                alive.Add(text);
                if (end == ".png" && rnd.Next(2) == 0)
                {
                    Put(drawer, $"{month}/{stem}.txt", text + "b");
                    alive.Add(text + "b");
                    File.AppendAllText(Path.Combine(drawer, month, "month.ini"), $"\n[{stem}.png]\nkind=diary\n");
                }
                continue;
            }
            var n = list[rnd.Next(list.Count)];
            try
            {
                switch (rnd.Next(4))
                {
                    case 0: store.Throw(n.File, Now + (uint)step); break;
                    case 1: store.Restore(n.File); break;
                    case 2: store.Rename(n.File, names[rnd.Next(names.Length)]); break;
                    default:
                        if (!n.File.EndsWith(".txt")) break;
                        string text = "note " + ++number;
                        byte[] was = File.ReadAllBytes(store.Full(n.File));
                        store.Write(n.File, was, text);
                        alive.Remove(Encoding.UTF8.GetString(was)); alive.Add(text);
                        break;
                }
                done++;
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { refused++; }
        }
        var found = Directory.EnumerateFiles(drawer, "*", SearchOption.AllDirectories).Where(f => Path.GetFileName(f) != "month.ini").Select(f => File.ReadAllText(f)).ToList();
        Check(found.Count == alive.Count && found.ToHashSet().SetEquals(alive), $"{found.Count} files, {alive.Count} expected");
        Check(File.ReadAllText(Path.Combine(card, "Music/a.mp3")) == "song" && File.ReadAllText(Path.Combine(card, "Drawer.txt")) == "beside" && Directory.GetFileSystemEntries(card).Length == 4 && Directory.GetFileSystemEntries(root).Length == 2, "Outside");
        Console.WriteLine($"PASS {done} random moves, renames and edits, {refused} refused: no note lost, nothing outside touched");
    }

    private static int Main(string[] args)
    {
        Console.OutputEncoding = Encoding.UTF8;
        if (args.Length == 0) { Console.Error.WriteLine("DrawerTests WORK [SETS] [SAMPLES]"); return 2; }
        work = Path.Combine(Path.GetFullPath(args[0]), $"drawer-{DateTime.Now:yyyyMMdd-HHmmss}-{Environment.ProcessId}");
        Directory.CreateDirectory(work);
        string? sets = args.Length > 1 && Directory.Exists(args[1]) ? args[1] : null, samples = args.Length > 2 && Directory.Exists(args[2]) ? args[2] : null;
        var jobs = new List<(string, Action)> { ("names", Names), ("lists", BadLists), ("text", Text), ("moves", Moves), ("gone", Gone), ("copies", Copies), ("together", Together), ("long", Long), ("many", Many), ("stamps", Stamps_), ("media", () => Media(samples)), ("chaos", Chaos) };
        if (sets != null) jobs.Insert(0, ("console", () => Console_(sets)));
        else Console.WriteLine("SKIP drawers of notes.c: no folder given");
        if (samples != null) jobs.Insert(1, ("samples", () => Samples(samples)));
        else Console.WriteLine("SKIP drawers of the player: no folder given");
        int failed = 0;
        void Run((string Name, Action Job) test)
        {
            if (args.Length > 3 && !args[3..].Contains(test.Name)) return;
            try { test.Job(); }
            catch (Exception e) { Interlocked.Increment(ref failed); Console.WriteLine($"FAIL {test.Name}: {e}"); }
        }
        // The one that measures runs alone.
        Run(jobs.Find(j => j.Item1 == "many"));
        Parallel.ForEach(jobs.Where(j => j.Item1 != "many"), new ParallelOptions { MaxDegreeOfParallelism = 5 }, Run);
        // The folder was made by this run.
        if (failed == 0) Directory.Delete(work, true);
        Console.WriteLine(failed == 0 ? "Drawer tests passed" : $"{failed} drawer tests failed, files in {work}");
        return failed == 0 ? 0 : 1;
    }
}
