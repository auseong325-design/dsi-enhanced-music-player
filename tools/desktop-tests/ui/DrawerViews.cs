using System.Diagnostics;
using System.Drawing.Imaging;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using DsiMusic.Desktop;

// The drawer page in the real window, over cards made from notes that the
// console player wrote (tools/desktop-tests/drawer/samples).
internal static partial class Program
{
    private static TextBox NoteWindow => Read<TextBox>("noteBox");
    private static ListBox TapeSongs => Read<ListBox>("songList");
    private static object? Opened(string name)
    {
        var o = typeof(StudioForm).GetField("opened", Private)!.GetValue(form);
        return o?.GetType().GetField(name)!.GetValue(o);
    }
    private static Note OpenedNote => (Note)Opened("Note")!;
    private static List<Note> Shown => Read<List<Note>>("shownNotes");
    private static void Set(string name, object? value) => typeof(StudioForm).GetField(name, Private)!.SetValue(form, value);

    private static bool Settled()
    {
        var wanted = Read<List<Note>>("thumbWanted");
        bool thumbs;
        lock (wanted) thumbs = wanted.Count > 0 || Read<bool>("thumbRuns");
        return !Read<bool>("noteScan") && Read<object?>("noteReading") == null && Read<object?>("noteWork") == null && Read<object?>("noteOpening") == null && !thumbs;
    }
    private static void Rest(string what)
    {
        WaitFor(Settled, what);
        // A list painted for the first time asks for its small pictures.
        int small = Read<Dictionary<string, Bitmap?>>("thumbs").Count;
        Render();
        WaitFor(Settled, what);
        if (Read<Dictionary<string, Bitmap?>>("thumbs").Count != small) Render();
    }
    private static void Quiet()
    {
        Set("messageUntil", 0L);
        SendMessage(form.Handle, 0x2a3, 0, 0);
    }
    private static void Take(int index)
    {
        Files.ClearSelected();
        Files.SelectedIndex = index;
        Rest("Open note " + index);
    }
    private static void Take(string file)
    {
        int i = Shown.FindIndex(n => n.File == file);
        Check(i >= 0, "Not shown: " + file + " / " + string.Join(", ", Shown.Select(n => n.File)));
        Take(i);
    }
    private static bool Moving => (bool)typeof(StudioForm).GetProperty("NotesMove", Private)!.GetValue(form)!;
    // A real click on a row: one change of the choice.
    private static void Press(int row)
    {
        var at = Files.GetItemRectangle(row);
        nint place = (at.X + 80) | ((at.Y + at.Height / 2) << 16);
        SendMessage(Files.Handle, 0x201, 1, place);
        SendMessage(Files.Handle, 0x202, 0, place);
        Render();
    }
    private static string Status => Read<string>("status");

    private static string Digest(string root) => string.Join("\n", Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories).Order(StringComparer.Ordinal)
        .Select(f => Path.GetRelativePath(root, f) + " " + Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(f))) + " " + File.GetLastWriteTimeUtc(f).Ticks));

    // A card as it could be after a few months of use. Invented words only.
    private static string MakeCard(string root, string samples)
    {
        string drawer = Path.Combine(root, "Drawer");
        void Raw(string file, byte[] data)
        {
            string path = Path.Combine(drawer, file);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllBytes(path, data);
        }
        void Text(string file, string text) => Raw(file, Encoding.UTF8.GetBytes(text));
        void From(string file, string sample) => Raw(file, File.ReadAllBytes(Path.Combine(samples, sample)));
        string[] bus = ["Music/01 여름 끝의 버스.mp3", "여름 끝의 버스", "오후네시"], sea = ["Music/바다 위의 라디오.mp3", "바다 위의 라디오", "파란 오후"],
            rain = ["Music/빗소리 정류장.mp3", "빗소리 정류장", "모래시계"];
        var months = new Dictionary<string, StringBuilder>();
        void Ini(string file, string kind, string date, string[]? song = null, string more = "")
        {
            string month = file[..file.IndexOf('/')];
            if (!months.TryGetValue(month, out var ini)) months[month] = ini = new();
            ini.Append($"[{file[(file.IndexOf('/') + 1)..]}]\nkind={kind}\ndate={date}\n{more}");
            if (song != null) ini.Append($"song={song[0]}\ntitle={song[1]}\nartist={song[2]}\nlen=200\n");
            ini.Append('\n');
        }
        Text("2026-12/1223-2114.txt", "[ ] 도서관 책 반납\n[x] 건전지 AA 네 개\n[ ] 민지한테 이어폰 돌려주기\n");
        Ini("2026-12/1223-2114.txt", "memo", "2026-12-23 21:14");
        Text("2026-12/1222-2341.txt", "막차 23:47\n2번 출구 쪽 정류장이 덜 붐빈다.\n이 노래 두 번 들으면 집.\n");
        Ini("2026-12/1222-2341.txt", "memo", "2026-12-22 23:41", bus, "pin=line\nat=84000\n");
        Text("2026-12/1221-1830.txt", "수요일 3시\n치과");
        Ini("2026-12/1221-1830.txt", "sticky", "2026-12-21 18:30", sea, "pin=song\ncolor=1\n");
        From("2026-12/1221-1812.png", "tour2/Drawer/2026-12/1223-2114.png");
        Ini("2026-12/1221-1812.png", "sticky", "2026-12-21 18:12", bus, "pin=song\ncolor=2\n");
        From("2026-12/1220-1602.png", "tour2/Drawer/2026-12/1223-2114-3.png");
        Ini("2026-12/1220-1602.png", "photo", "2026-12-20 16:02", sea, "at=31000\n");
        From("2026-12/1219-2205.png", "diary/Drawer/2026-12/1223-2114.png");
        From("2026-12/1219-2205.txt", "diary/Drawer/2026-12/1223-2114.txt");
        Ini("2026-12/1219-2205.png", "diary", "2026-12-19 22:05", rain, "weather=4\n");
        From("2026-12/1218-1927.gif", "flip3/Drawer/2026-12/1223-2114.gif");
        Ini("2026-12/1218-1927.gif", "flip", "2026-12-18 19:27", bus);
        From("2026-12/1217-0815.wav", "voice/Drawer/2026-12/1223-2114.wav");
        Ini("2026-12/1217-0815.wav", "voice", "2026-12-17 08:15", rain, "at=62500\n");
        From("2026-11/1129-1410.png", "paint2/Drawer/2026-12/1223-2114.png");
        Ini("2026-11/1129-1410.png", "paint", "2026-11-29 14:10", sea);
        Text("2026-11/1121-1202.txt", "떡볶이 2인분 + 튀김\n현금만 받음\n");
        Ini("2026-11/1121-1202.txt", "memo", "2026-11-21 12:02");
        Raw("2026-11/1114-2010.txt", [0xef, 0xbb, 0xbf, .. Encoding.UTF8.GetBytes("Things to pack\r\ncharger\r\numbrella\r\n")]);
        Ini("2026-11/1114-2010.txt", "memo", "2026-11-14 20:10", rain);
        From("2026-11/1103-2333.wav", "voice/Drawer/2026-12/1223-2114-2.wav");
        Ini("2026-11/1103-2333.wav", "voice", "2026-11-03 23:33");
        From("2026-08/0816-1330.png", "diary2/Drawer/2026-12/1223-2114.png");
        From("2026-08/0816-1330.txt", "diary2/Drawer/2026-12/1223-2114.txt");
        Ini("2026-08/0816-1330.png", "diary", "2026-08-16 13:30", bus, "weather=1\n");
        Text("2026-08/0802-0915.txt", "바다 가는 버스 9시 40분\n수건, 선크림, 물\n");
        Ini("2026-08/0802-0915.txt", "memo", "2026-08-02 09:15", sea);
        From("GIF/20261017-190512.gif", "film/Drawer/GIF/20261223-211455.gif");
        Text("undated/메모.txt", "와이파이 비밀번호는 냉장고 옆 종이에\n");
        From("Stickers/stamp-001.png", "paint2/Drawer/Stickers/stamp-001.png");
        From("Stickers/stamp-002.png", "paint2/Drawer/Stickers/stamp-002.png");
        foreach (string tape in Directory.GetFiles(Path.Combine(samples, "tape3/Drawer/Mixtapes"))) Raw("Mixtapes/" + Path.GetFileName(tape), File.ReadAllBytes(tape));
        Text("Trash/1201-0900.txt", "버린 메모\n");
        months["Trash"] = new("[1201-0900.txt]\nkind=memo\ndate=2026-12-01 09:00\ndeleted=2026-12-05 10:11\nfrom=/Drawer/2026-12/1201-0900.txt\n");
        foreach (var (month, ini) in months) Text(month + "/month.ini", ini.ToString());
        Directory.CreateDirectory(Path.Combine(root, "Music"));
        File.WriteAllText(Path.Combine(root, "Music", "keep.txt"), "not of the drawer");
        return drawer;
    }

    private static string MakeSongs(string temp)
    {
        string folder = Directory.CreateDirectory(Path.Combine(temp, "노래")).FullName;
        Tagged(Path.Combine(folder, "01 여름 끝의 버스.mp3"), "여름 끝의 버스", "오후네시", "막차 노트");
        Tagged(Path.Combine(folder, "sea.mp3"), "바다 위의 라디오", "파란 오후", "작은 라디오 2008");
        Tagged(Path.Combine(folder, "가로등이 켜질 때.mp3"), "가로등이 켜질 때", "모래시계", "창가의 오후");
        Tagged(Path.Combine(folder, "other.mp3"), "Blue Hour", "Paper Lantern", "Night Bus");
        return folder;
    }

    private static void Notes(TestLink link, string temp, string samples)
    {
        // Work that was awaited returns to this thread, as it does in the running app.
        WindowsFormsSynchronizationContext.AutoInstall = false;
        SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
        using var ui = Open(link);
        string card = Directory.CreateDirectory(Path.Combine(temp, "CARD")).FullName, drawer = MakeCard(card, samples), songs = MakeSongs(temp);
        var scan = ui.ImportFolder(songs);
        WaitFor(() => scan.IsCompleted && !ui.TagsPending, "Songs");

        // Nothing is open: the page says what to do and touches nothing.
        Key(Keys.F7);
        Check(Read<Sheet>("page") == Sheet.Drawer && Active("empty") && Active("change.dir") && !Active("kind.all") && !Files.Visible, "Empty page");
        Quiet();
        Render(Environment.GetEnvironmentVariable("DSI_PART") is null or "2" ? "drawer-none" : null);
        string before = Digest(card);
        Call("UseDrawer", card, true);
        WaitFor(() => Read<bool>("notesRead"), "Card");
        Rest("First note");
        Check(Preferences.Read(settings).Drawer == drawer, "The drawer is remembered: " + Preferences.Read(settings).Drawer);
        Check(string.Join(" ", Read<int[]>("noteCounts")) == "21 6 2 1 2 2 2 1 5 2 1", "Counts " + string.Join(" ", Read<int[]>("noteCounts")));
        if (Environment.GetEnvironmentVariable("DSI_GALLERY") is { Length: > 0 } gallery)
        {
            Notebook(ui, gallery);
            return;
        }
        // Three parts that can run side by side: DSI_PART=1, 2 or 3; without it all of them.
        string part = Environment.GetEnvironmentVariable("DSI_PART") ?? "";
        if (part is "" or "1") Every(ui, before, card);
        if (part is "" or "2") Look(ui, before, card);
        if (part is "" or "3") Work(ui, card, drawer, temp);
    }

    // ---- Looking changes nothing --------------------------------------------

    private static void Every(StudioForm ui, string before, string card)
    {
        foreach (bool library in new[] { false, true })
        {
            if (ui.LibraryLayout != library) Click("layout");
            foreach (var size in new[] { new Size(1060, 660), new Size(884, 562), new Size(1500, 900) })
            {
                ui.ClientSize = size;
                foreach (string kind in new[] { "all", "0", "1", "2", "3", "4", "5", "6", "8", "9", "trash" })
                {
                    Click("kind." + kind);
                    Rest("Kind " + kind);
                    for (int i = 0; i < Files.Items.Count && (size.Width == 1060 || i < 2); i++)
                    {
                        Take(i);
                        Check(Opened("Trouble") == null && OpenedNote.File == Shown[i].File, $"Note {Shown[i].File}: {Opened("Trouble")}");
                        foreach (var window in new Control[] { NoteWindow, TapeSongs }.Where(w => w.Visible))
                            Check(ui.ClientRectangle.Contains(window.Bounds) && !window.Bounds.IntersectsWith(Files.Bounds) && window.Height > 40 && window.Width > 100, $"{window.GetType().Name} {window.Bounds} beside {Files.Bounds} in {ui.ClientSize}, {Shown[i].File} at {Read<float>("zoom")}, {Call("Parts")}");
                    }
                }
            }
            ui.ClientSize = new Size(1060, 660);
        }
        Check(before == Digest(card), "Looking changed the card");
        Console.WriteLine("PASS drawer page: every kind and note in both layouts and three sizes, the card unchanged");
    }

    private static void Look(StudioForm ui, string before, string card)
    {
        // For review, and for the guides.
        if (!ui.LibraryLayout) Click("layout");
        foreach (var (name, kind, file) in new[] { ("photo", "all", "2026-12/1220-1602.png"), ("memo", "0", "2026-12/1222-2341.txt"), ("diary", "3", "2026-12/1219-2205.png"),
                     ("film", "4", "2026-12/1218-1927.gif"), ("voice", "5", "2026-12/1217-0815.wav"), ("tape", "8", "Mixtapes/For Minji.m3u8") })
        {
            Click("kind." + kind);
            Take(file);
            Quiet();
            Render("drawer-" + name);
            if (name != "photo") continue;
            Click("lang");
            Rest("English");
            Quiet();
            Render("drawer-photo-en");
            Click("lang");
        }
        Click("kind.all");
        Rest("All");

        // Months.
        string months = string.Join(" ", Read<List<(string Month, int Count)>>("noteMonths").Select(m => m.Month + "=" + m.Count));
        Check(months == "2026-12=8 2026-11=4 2026-10=1 2026-08=2 -=6", "Months " + months);
        Set("noteMonth", "2026-11");
        Call("FilterNotes", (object?)null);
        Rest("November");
        Check(Shown.Count == 4 && Shown.All(n => n.Folder == "2026-11"), "November " + Shown.Count);
        Click("kind.0");
        Check(Shown.Count == 2, "Memos of November");
        Set("noteMonth", "");
        Click("kind.all");

        // Search: words, the song, dates in several forms, several words.
        foreach (var (query, count) in new[] { ("선크림", 1), ("UMBRELLA", 1), ("여름 끝의 버스", 5), ("모래시계", 3), ("2026-11", 4), ("11/21", 1), ("12월 23일", 1), ("민지 12월", 1), ("wifi", 0), ("냉장고", 1) })
        {
            Call("SetNoteQuery", query);
            Check(Shown.Count == count, $"Search {query}: {Shown.Count} {string.Join(" ", Shown.Select(n => n.File))}");
            Rest("Search " + query);
        }
        Call("SetNoteQuery", "없는 말");
        Render("drawer-nothing");
        Check(!Files.Visible && Opened("Note") == null && Active("clear.filter"), "No match");
        Key(Keys.Escape);
        Check(Shown.Count == 21, "Esc ends the search " + Shown.Count);
        Rest("All again");

        // A film moves by the clock, stops, and is placed by hand.
        Click("kind.4");
        Take("GIF/20261017-190512.gif");
        Check(((NoteFilm)Opened("Film")!).Count == 41 && OpenedNote.When == new DateTime(2026, 10, 17, 19, 5, 0), "How a drawing was made");
        Render("drawer-making");
        Take("2026-12/1218-1927.gif");
        Check(Active("note.play") && Active("note.seek") && Active("note.large") && Prefs.Motion == Moving, "Film keys");
        if (!Read<bool>("filmRuns")) Click("note.play");
        int first = Read<int>("filmPage");
        var watch = Stopwatch.StartNew();
        while (Read<int>("filmPage") == first && watch.ElapsedMilliseconds < 4000) { Call("Tick"); Application.DoEvents(); Thread.Sleep(5); }
        Check(Read<int>("filmPage") != first, "The film moves");
        Partial(ui);
        Click("note.play");
        Check(!Read<bool>("filmRuns"), "The film stops");
        Click("note.seek", fraction: .02f);
        Check(Read<int>("filmPage") == 0, "First page");
        Click("note.seek", fraction: .98f);
        Check(Read<int>("filmPage") == ((NoteFilm)Opened("Film")!).Count - 1, "Last page " + Read<int>("filmPage"));
        Click("note.large");
        Check(Read<bool>("noteLarge") && !Files.Visible && Active("note.small") && !Active("kind.all"), "Large view");
        Rest("Large");
        Render("drawer-large");
        Key(Keys.Escape);
        Check(!Read<bool>("noteLarge") && Files.Visible, "Esc leaves the large view");

        // Sound, silent in tests.
        Click("kind.5");
        Rest("Voice");
        Click("note.play");
        WaitFor(() => Read<bool>("voiceOn") && Read<System.Windows.Media.MediaPlayer?>("voice") is { } v && v.Position.TotalSeconds > .15, "The recording plays");
        Check(Read<System.Windows.Media.MediaPlayer>("voice").IsMuted && Moving, "Silent in the test");
        Partial(ui);
        Click("note.seek", fraction: .5f);
        Click("note.play");
        Check(!Read<bool>("voiceOn") && Read<double>("voiceAt") > .1, "Pause keeps the place");
        Click("note.play");
        WaitFor(() => !Read<bool>("voiceOn"), "The recording ends");
        Click("nav.Music");
        Check(Read<object?>("voice") == null, "Leaving the page closes the sound");

        // The song of that time.
        Key(Keys.F7);
        Rest("Back");
        Click("kind.0");
        Take("2026-12/1222-2341.txt");
        Check(Active("note.song") && Active("note.listen"), "The song is known");
        Click("note.song");
        Check(Read<Sheet>("page") == Sheet.Music && Files.SelectedItems.Count == 1 && RowText(Files.SelectedItems[0]!, "Path").EndsWith("01 여름 끝의 버스.mp3"), "Show in my music");
        Key(Keys.F7);
        Click("kind.1");
        Take("2026-12/1221-1830.txt");
        Check(((string)Opened("Song")!).EndsWith("sea.mp3"), "Found by title and artist: " + Opened("Song"));
        Click("kind.all");
        Take("2026-12/1219-2205.png");
        Check(Opened("Song") == null && !Active("note.song") && !Active("note.listen"), "A song that is not here");
        Check(Active("note.words"), "Diary text");
        Click("note.words");
        Check(NoteWindow.Visible && NoteWindow.ReadOnly && NoteWindow.Text.Length > 0 && !Active("note.edit"), "Diary words are read only");
        Click("note.picture");
        Check(!NoteWindow.Visible, "Picture again");

        // Tapes: both sides, songs that are here and not.
        Click("kind.8");
        Take("Mixtapes/For Minji.m3u8");
        Check(TapeSongs.Visible && TapeSongs.Items.Count == 6, "Two sides, four songs " + TapeSongs.Items.Count);
        Click("note.songs");
        WaitFor(() => Read<Sheet>("page") == Sheet.Music, "Songs of the tape");
        Check(Files.SelectedItems.Count == 1 && Files.Items.Count == 4, "One song is here " + Files.SelectedItems.Count);
        Key(Keys.F7);
        Click("kind.all");
        Key(Keys.Control | Keys.L);
        Check(before == Digest(card), "Looking changed the card");
        Console.WriteLine("PASS drawer page: months, search, films, sound, the song of that time, tapes; the card unchanged");
    }

    // The quick repaint of the moving part gives the same picture as a whole one.
    private static void Partial(StudioForm ui)
    {
        Quiet();
        Render();
        var parts = Call("Parts")!;
        RectangleF Part(string name) => (RectangleF)parts.GetType().GetProperty(name)!.GetValue(parts)!;
        float z = Read<float>("zoom");
        var area = RectangleF.Union(Part("View"), Part("Tools"));
        var clip = Rectangle.Inflate(Rectangle.Round(new RectangleF(area.X * z, area.Y * z, area.Width * z, area.Height * z)), -1, -1);
        using var whole = new Bitmap(ui.Width, ui.Height);
        using var quick = new Bitmap(ui.Width, ui.Height);
        var paint = typeof(StudioForm).GetMethod("OnPaint", Private)!;
        bool runs = Read<bool>("filmRuns"), voice = Read<bool>("voiceOn");
        double at = Read<double>("voiceAt");
        using (var g = Graphics.FromImage(whole)) paint.Invoke(ui, [new PaintEventArgs(g, ui.ClientRectangle)]);
        int hits = Hits.Count;
        using (var g = Graphics.FromImage(quick)) { g.DrawImageUnscaled(whole, 0, 0); g.SetClip(clip); paint.Invoke(ui, [new PaintEventArgs(g, clip)]); }
        Check(Hits.Count == hits, "The quick repaint keeps the keys " + Hits.Count);
        int differ = 0;
        for (int y = clip.Top; y < clip.Bottom; y += 2)
            for (int x = clip.Left; x < clip.Right; x += 2)
                if (whole.GetPixel(x, y) != quick.GetPixel(x, y)) differ++;
        // The place moves on between the two; only a few columns may differ.
        Check(differ < clip.Width * clip.Height / 4 / 20, $"Quick repaint: {differ} dots differ ({runs} {voice} {at})");
    }

    // ---- Buttons --------------------------------------------------------------

    private static void Work(StudioForm ui, string card, string drawer, string temp)
    {
        string At(string file) => Path.Combine(drawer, file.Replace('/', '\\'));
        string outside = Digest(Path.Combine(card, "Music"));

        // Words: only a button writes, and only what was typed changes.
        Click("kind.0");
        Take("2026-11/1114-2010.txt");
        Click("note.edit");
        Check(Read<bool>("editing") && !NoteWindow.ReadOnly && Active("note.cancel") && !Active("note.save") && !Active("note.throw"), "Editing");
        NoteWindow.SelectAll();
        NoteWindow.SelectedText = "Things to pack\r\ncharger, 이어폰\r\n";
        Render("drawer-edit");
        var asked = new List<string>();
        ui.Answer = text => { asked.Add(text); return false; };
        Press(0);
        Check(asked.Count == 1 && Read<bool>("editing") && Files.SelectedIndices.Count == 1 && Shown[Files.SelectedIndex].File == "2026-11/1114-2010.txt", "Staying keeps the words");
        Click("nav.Music");
        Check(Read<Sheet>("page") == Sheet.Drawer && asked.Count == 2, "No other page either");
        Key(Keys.Control | Keys.S);
        Check(!Read<bool>("editing") && File.ReadAllBytes(At("2026-11/1114-2010.txt")).AsSpan().SequenceEqual((byte[])[0xef, 0xbb, 0xbf, .. Encoding.UTF8.GetBytes("Things to pack\r\ncharger, 이어폰\r\n")]), "Saved with its mark and line ends");
        Click("note.edit");
        NoteWindow.Text = "nothing";
        ui.Answer = text => { asked.Add(text); return true; };
        Key(Keys.Escape);
        Check(!Read<bool>("editing") && NoteWindow.Text.StartsWith("Things") && asked.Count == 3, "Esc gives the old words back");
        // Changed elsewhere while it was open: nothing is lost.
        Click("note.edit");
        NoteWindow.Text = "mine";
        File.WriteAllText(At("2026-11/1114-2010.txt"), "theirs, written elsewhere");
        Key(Keys.Control | Keys.S);
        Check(Read<bool>("editing") && File.ReadAllText(At("2026-11/1114-2010.txt")).StartsWith("theirs") && Status.Length > 0, "A newer file is kept: " + Status);
        Key(Keys.Escape);
        Click("refresh.files");
        Rest("Again");
        Check(NoteWindow.Text.StartsWith("theirs"), "Read again");
        // Without the right to write, the words stay in the window.
        Click("note.edit");
        NoteWindow.Text = "locked";
        File.SetAttributes(At("2026-11/1114-2010.txt"), FileAttributes.ReadOnly);
        Key(Keys.Control | Keys.S);
        Check(Read<bool>("editing") && NoteWindow.Text == "locked" && File.ReadAllText(At("2026-11/1114-2010.txt")).StartsWith("theirs"), "Write-protected: " + Status);
        File.SetAttributes(At("2026-11/1114-2010.txt"), FileAttributes.Normal);
        Key(Keys.Control | Keys.S);
        Check(!Read<bool>("editing") && File.ReadAllText(At("2026-11/1114-2010.txt")) == "locked", "Written after that");

        // Away and back.
        string clean = Digest(drawer);
        Click("kind.all");
        Take("2026-12/1219-2205.png");
        Click("note.throw");
        Rest("Thrown away");
        Check(!File.Exists(At("2026-12/1219-2205.png")) && !File.Exists(At("2026-12/1219-2205.txt")) && Shown.Count == 20 && Opened("Note") != null, "The page and its words go together");
        Click("kind.trash");
        Rest("Bin");
        Check(Shown.Count == 2 && !Active("note.throw") && !Active("note.name") && Active("note.back"), "Bin " + Shown.Count);
        Render("drawer-bin");
        Take(Shown.First(n => n.Kind == NoteKind.Diary).File);
        Click("note.back");
        Rest("Put back");
        Check(File.Exists(At("2026-12/1219-2205.png")) && File.Exists(At("2026-12/1219-2205.txt")) && Shown.Count == 1, "Back in its place");
        string Contents(string digest) => string.Join("\n", digest.Split('\n').Select(l => l[..l.LastIndexOf(' ')]).Where(l => !l.Contains("month.ini")));
        Check(Contents(Digest(drawer)) == Contents(clean), "Every file is as before");

        // Names.
        Click("kind.0");
        Take("undated/메모.txt");
        ui.RenameNote(Read<DrawerStore>("drawer"), "undated/메모.txt", "집 와이파이");
        Rest("New name");
        Check(File.Exists(At("undated/집 와이파이.txt")) && OpenedNote.File == "undated/집 와이파이.txt", "New name, still open: " + OpenedNote.File);
        ui.RenameNote(Read<DrawerStore>("drawer"), "undated/집 와이파이.txt", "..\\x");
        Rest("Bad name");
        Check(File.Exists(At("undated/집 와이파이.txt")) && Status.Length > 0, "A bad name is refused: " + Status);

        // Copies as ordinary files.
        string place = Directory.CreateDirectory(Path.Combine(temp, "copies")).FullName;
        Click("kind.all");
        Files.ClearSelected();
        for (int i = 0; i < Files.Items.Count; i++) Files.SetSelected(i, true);
        Rest("All chosen");
        Check(!Active("note.name"), "One name at a time");
        Render("drawer-many");
        ui.CopyNotes(Read<DrawerStore>("drawer"), Shown.ToArray(), place);
        Rest("Copied");
        Check(Directory.GetFiles(place, "*", SearchOption.AllDirectories).Length >= 20, "Copies " + Directory.GetFiles(place, "*", SearchOption.AllDirectories).Length);

        // Backup and restore.
        string safe = Directory.CreateDirectory(Path.Combine(temp, "backups")).FullName;
        ui.BackUpDrawer(Read<DrawerStore>("drawer"), safe);
        Rest("Backup");
        string made = Directory.GetDirectories(safe).Single();
        Check(Path.GetFileName(made).StartsWith("Drawer 20"), "Backup folder " + made);
        File.Delete(At("2026-08/0802-0915.txt"));
        File.WriteAllText(At("2026-12/1223-2114.txt"), "newer words");
        File.SetLastWriteTimeUtc(At("2026-12/1223-2114.txt"), DateTime.UtcNow.AddHours(1));
        asked.Clear();
        ui.Answer = text => { asked.Add(text); return asked.Count == 1; };
        var back = ui.RestoreDrawer(Read<DrawerStore>("drawer"), made);
        WaitFor(() => back.IsCompleted, "Restore");
        Rest("Restored");
        Check(asked.Count == 2 && File.Exists(At("2026-08/0802-0915.txt")) && File.ReadAllText(At("2026-12/1223-2114.txt")) == "newer words", "Newer words stay unless the user says so: " + string.Join(" | ", asked));
        ui.Answer = text => { asked.Add(text); return true; };
        back = ui.RestoreDrawer(Read<DrawerStore>("drawer"), made);
        WaitFor(() => back.IsCompleted, "Restore all");
        Rest("Restored all");
        Check(asked.Count == 3 && File.ReadAllText(At("2026-12/1223-2114.txt")).StartsWith("[ ] 도서관"), "Replaced after yes");
        // A backup opens like a card.
        Call("UseDrawer", made, true);
        WaitFor(() => Read<DrawerStore>("drawer").Root == made && Settled(), "Backup opened");
        Click("kind.all");
        Check(Shown.Count == 21, "The backup is whole " + Shown.Count);
        // Over Wi-Fi: a page goes with its words, and every file knows its folder.
        Take("2026-12/1219-2205.png");
        Click("note.send");
        Check(Read<Sheet>("page") == Sheet.Send && Files.Items.Count == 2 && Read<string>("destination") == "auto" && Files.Items.Cast<object>().All(r => RowText(r, "Detail") == "Drawer"), "On the list to send");
        Render("drawer-send");
        Click("send.clear");
        // The folder of a backup may have any name.
        string renamed = Path.Combine(safe, "old notes");
        Key(Keys.F7);
        Call("UseDrawer", card, true);
        WaitFor(() => Read<DrawerStore>("drawer").Root == drawer && Settled(), "Card between");
        Directory.Move(made, renamed);
        Call("UseDrawer", renamed, true);
        WaitFor(() => Read<DrawerStore>("drawer").Root == renamed && Settled(), "Renamed backup");
        Take("2026-08/0802-0915.txt");
        Click("note.send");
        Check(Files.Items.Count == 1 && Read<string>("destination") == "Drawer", "Sent to the drawer");
        Click("send.clear");
        Key(Keys.F7);
        Call("UseDrawer", card, true);
        WaitFor(() => Read<DrawerStore>("drawer").Root == drawer && Settled(), "Card again");

        // Stamps.
        string picture = Path.Combine(temp, "꽃.png");
        using (var b = new Bitmap(200, 120)) { using (var g = Graphics.FromImage(b)) g.FillEllipse(Brushes.OrangeRed, 20, 10, 100, 100); b.Save(picture, ImageFormat.Png); }
        Check((bool)Call("DropStamps", (object)new[] { picture })!, "Pictures dropped on the page");
        Rest("Stamps");
        Check(Shown.Count == 3 && OpenedNote.File == "Stickers/stamp-003.png", "The new stamp is chosen: " + OpenedNote.File);
        using (var stamp = new Bitmap(At("Stickers/stamp-003.png"))) Check(stamp.Width <= 64 && stamp.Height <= 64, "Size of the stamp " + stamp.Size);
        Render("drawer-stamps");

        // A song from the drawer starts where the note was made.
        Click("kind.0");
        Take("2026-12/1222-2341.txt");
        Click("note.listen");
        Check(Read<double>("startAt") == 84 && Status.Length > 0, "Starts at 1:24");

        // The card is pulled out.
        Take("2026-12/1222-2341.txt");
        string gone = card + " away";
        Directory.Move(card, gone);
        Click("note.throw");
        Rest("No card");
        Check(!Read<bool>("notesRead") && Active("empty") && !Files.Visible && Status.Length > 0 && !Directory.Exists(card), "The page closes and makes nothing: " + Status);
        Render("drawer-gone");
        Directory.Move(gone, card);
        Click("refresh.files");
        Rest("Back again");
        Check(Read<bool>("notesRead") && Shown.Count > 0 && File.Exists(At("2026-12/1222-2341.txt")), "The card is back");
        Check(outside == Digest(Path.Combine(card, "Music")) && Directory.GetFileSystemEntries(card).Length == 2, "Nothing beside the drawer changed");
        ui.Answer = null;
        Console.WriteLine("PASS drawer page: editing, bin, names, copies, backup and restore, stamps, a card that goes away");
    }

    // ---- Pictures of every skin ---------------------------------------------

    private static void Notebook(StudioForm ui, string how)
    {
        // "1" or "1.5" times, optionally "sharp", "ds", "one" note and a list of skins.
        var words = how.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        float scale = float.Parse(words[0], System.Globalization.CultureInfo.InvariantCulture);
        bool ds = words.Contains("ds");
        if (words.Contains("sharp") == Prefs.Blur) { Key(Keys.F6); Click("blur"); Key(Keys.F7); }
        Prefs.Motion = false;
        foreach (string id in skins.Where(id => words.Length == words.Count(w => w is "ds" or "sharp" or "one" || char.IsDigit(w[0])) || words.Contains(id)))
        {
            Call("SelectSkin", Read<ThemeBank>("bank").Skins.Single(s => s.Id == id), false);
            if (ui.LibraryLayout == ds) Click("layout");
            // Once in the usual window without the zoom of Windows; the larger
            // ones as the automatic scale chooses them, in a low window.
            ui.SetScale(scale == 1 ? 100 : 0);
            ui.MinimumSize = Size.Empty;
            ui.ClientSize = new Size((int)(1060 * scale), (int)((scale == 1 ? 660 : 562) * scale));
            Check(Math.Abs(Read<float>("zoom") - scale) < .01, "Scale " + Read<float>("zoom"));
            foreach (bool english in new[] { false, true })
            {
                if (Prefs.English != english) Click("lang");
                foreach (var (name, kind, file) in new[] { ("photo", "all", "2026-12/1220-1602.png"), ("memo", "0", "2026-12/1222-2341.txt"), ("tape", "8", "Mixtapes/For Minji.m3u8"), ("making", "4", "GIF/20261017-190512.gif") }.Take(words.Contains("one") ? 1 : 4))
                {
                    Click("kind." + kind);
                    Take(file);
                    Quiet();
                    Rest(id);
                    Render($"{id}-{name}-{(english ? "en" : "ko")}-{words[0]}{(ds ? "-ds" : "")}{(Prefs.Blur ? "" : "-sharp")}");
                }
            }
            if (Prefs.English) Click("lang");
        }
    }
}
