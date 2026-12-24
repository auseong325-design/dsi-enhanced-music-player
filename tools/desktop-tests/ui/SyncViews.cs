using System.Drawing.Imaging;
using System.Reflection;
using System.Text;
using DsiMusic.Desktop;

// The page that keeps a card and this PC the same, in the real window.
//   DSI_SYNC       folder with songs that can be played, in folders of their own
//   DSI_SYNC_DRAWER tools/desktop-tests/drawer/samples
//   DSI_GALLERY    skins to draw, "crystal,matte"
// The card is a folder: no drive of this PC is looked at.
internal static partial class Program
{
    private static void SyncRest(string what)
    {
        WaitFor(() => Read<object?>("syncWork") == null && Read<object?>("monthReading") == null, what);
        for (int i = 0; i < 10; i++) { Application.DoEvents(); Thread.Sleep(10); }
        Render();
    }
    private static void Both(string name)
    {
        Quiet();
        Render(name);
        Prefs.English = true;
        Set("heardSaid", "");
        Render(name + "-en");
        Prefs.English = false;
        Render();
    }
    private static string Below(string root, string folder) => !Directory.Exists(Path.Combine(root, folder)) ? "" :
        string.Join(" ", Directory.EnumerateFiles(Path.Combine(root, folder), "*", SearchOption.AllDirectories).Select(f => Path.GetRelativePath(root, f).Replace('\\', '/')).Order(StringComparer.Ordinal));

    // A memo with a photo is one line of the drawer; a key shows the photo.
    private static void MemoPhotos(StudioForm ui, string card)
    {
        string photo = Path.Combine(card, "Drawer/2026-12/1223-2114-p.jpg");
        using (var picture = new Bitmap(256, 192))
        {
            using (var g = Graphics.FromImage(picture))
            {
                g.Clear(Color.FromArgb(120, 170, 205));
                g.FillRectangle(Brushes.Peru, 0, 130, 256, 62);
                g.FillEllipse(Brushes.Khaki, 180, 20, 40, 40);
                g.FillRectangle(Brushes.Firebrick, 40, 80, 90, 60);
            }
            picture.Save(photo, ImageFormat.Jpeg);
        }
        Key(Keys.F7);
        Call("UseDrawer", card, true);
        WaitFor(() => Read<bool>("notesRead"), "Drawer");
        Rest("Drawer");
        Check(Shown.Any(n => n.Name == "1223-2114.txt") && !Shown.Any(n => n.Name.EndsWith(".jpg")), "One line for both");
        Take("2026-12/1222-2341.txt");
        Check(!Active("note.photo") && Active("note.edit"), "No key without a photo");
        Take("2026-12/1223-2114.txt");
        Check(Active("note.photo") && !Active("note.large"), "The words first");
        Both("memo-words");
        Click("note.photo");
        WaitFor(() => Opened("Picture") != null, "Photo");
        Rest("Photo");
        Check(Active("note.photo") && Active("note.large"), "The photo");
        Both("memo-photo");
        Click("note.large");
        Rest("Large");
        Both("memo-large");
        Click("note.photo");
        Rest("Words again");
        Check(!Active("note.large") && !Read<bool>("noteLarge"), "The words again");
        Click("note.photo");
        WaitFor(() => Opened("Picture") != null, "Photo again");
        Rest("Photo again");
        Click("note.edit");
        Check(Read<bool>("editing") && !Active("note.photo") && !Active("note.large"), "Editing shows the words");
        Render("memo-edit");
        Click("note.cancel");
        // A photo that cannot be read says so and leaves the words.
        File.WriteAllBytes(photo, [1, 2, 3]);
        Click("note.photo");
        WaitFor(() => Status.Contains("사진을 읽지"), "Damaged");
        Check(Status.Contains("사진을 읽지") && !Active("note.large"), "Damaged: " + Status);
        foreach (string id in (Environment.GetEnvironmentVariable("DSI_GALLERY") ?? "").Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            Call("SelectSkin", Read<ThemeBank>("bank").Skins.Single(k => k.Id == id), false);
            Quiet();
            Render("memo-skin-" + id);
        }
        Click("nav.Devices");
        Click("device.sync");
        SyncRest("back at the sync");
        Console.WriteLine("PASS a memo and its photo in the drawer: one line, a key for the photo, large, editing, a damaged one");
    }

    private static void SyncViews(TestLink link, string temp, string songs, string samples)
    {
        WindowsFormsSynchronizationContext.AutoInstall = false;
        SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
        string card = Directory.CreateDirectory(Path.Combine(temp, "CARD")).FullName, pc = Path.Combine(temp, "Music"), copy = Path.Combine(temp, "Backup", "Drawer");
        foreach (string f in Directory.EnumerateFiles(songs, "*.mp3", SearchOption.AllDirectories))
        {
            string to = Path.Combine(pc, Path.GetRelativePath(songs, f));
            Directory.CreateDirectory(Path.GetDirectoryName(to)!);
            File.Copy(f, to);
        }
        string summer = Path.Combine(pc, "여름 라디오"), night = Path.Combine(pc, "Night Bus"), list = Path.Combine(pc, "버스에서.m3u8");
        File.WriteAllText(list, "#EXTM3U\nNight Bus/01 Blue Hour.mp3\n여름 라디오/02 종이배.mp3\nnot here.mp3\n");
        MakeCard(card, samples);
        Directory.CreateDirectory(Path.Combine(card, "_dsimusic", "wifi"));

        using var ui = Open(link);
        ui.Answer = _ => true;
        var scan = ui.ImportFolder(pc);
        WaitFor(() => scan.IsCompleted && !ui.TagsPending, "Songs");
        Click("nav.Devices");
        Click("device.sync");
        SyncRest("no card");
        Check(!Active("sync.go") && !Active("sync.take") && !Active("sync.save") && Active("sync.first"), "Nothing is there");
        Both("sync-none");
        string before = Digest(card);
        ui.SyncRoots = [card];
        Call("DevicesChanged");
        WaitFor(() => Read<string?>("syncRoot") == card, "Card");
        SyncRest("card");
        Check(Digest(card) == before, "Looking at a card writes nothing");

        ui.AddSyncList(summer);
        ui.AddSyncList(night);
        ui.AddSyncList(list);
        Render();
        Check(Active("sync.go"), "Compare");
        Click("sync.go");
        SyncRest("compared");
        var plan = Read<SyncPlan>("syncPlan");
        Check(plan is { Send.Count: 6, Left.Count: 1, Lists.Count: 1 } && !Directory.Exists(Path.Combine(card, "music", "Night Bus")), $"Plan {plan.Send.Count} {plan.Left.Count}, nothing sent yet");
        Both("sync-plan");
        Click("sync.more");
        Both("sync-lists");
        Click("sync.go");
        SyncRest("sent");
        Check(Below(card, "music").Split(".mp3").Length == 7 && Below(card, "music").Contains("music/버스에서.m3u8") && Read<string>("syncSaid").Contains("6곡"), Below(card, "music") + Read<string>("syncSaid") + Status);
        Both("sync-done");
        Check(SyncChoice.Load(Path.Combine(Path.GetDirectoryName(settings)!, "sync")).Lists.Count == 3, "The lists are remembered");

        // A changed song, one that is gone, and the choice to take it off the card.
        File.Copy(Path.Combine(night, "02 Paper Boats.mp3"), Path.Combine(summer, "03 버스 창가.mp3"), true);
        File.Delete(Path.Combine(night, "03 Last Stop.mp3"));
        Click("sync.go");
        SyncRest("compared again");
        plan = Read<SyncPlan>("syncPlan");
        Check(plan is { Send.Count: 1, Gone.Count: 1 }, "One each");
        Both("sync-changes");
        Click("sync.more");
        Click("sync.remove.1");
        Click("sync.go");
        SyncRest("taken off");
        Check(!File.Exists(Path.Combine(card, "music/Night Bus/03 Last Stop.mp3")) && Below(card, "_dsimusic/trash").Contains("Last Stop"), "In the trash of the card " + Below(card, "_dsimusic/trash"));

        // The song of the console, here and from its place.
        CardRecord.Write(Path.Combine(card, "_dsimusic.cfg"), Encoding.UTF8.GetBytes("volume=4\npath=sd:/music/여름 라디오/01 여름 한낮의 라디오.mp3\npos_ms=192000\n"));
        Call("SyncLook");
        WaitFor(() => Read<object?>("syncSong") != null, "Song of the console");
        SyncRest("offer");
        Check(Active("sync.take") && !Active("sync.give"), "Offered");
        Check(Read<string?>("currentSong") == null, "Never by itself");
        Both("sync-offer");
        Click("sync.take");
        SyncRest("take");
        WaitFor(() => Read<bool>("playing"), "Plays here");
        Check(Read<string?>("currentSong") == Path.Combine(summer, "01 여름 한낮의 라디오.mp3") && Read<double>("startAt") == 0, "The same song here " + Read<string?>("currentSong"));
        WaitFor(() => (double)typeof(StudioForm).GetProperty("PlayTime", Private)!.GetValue(form)! >= 191, "From its place");
        Check(!Active("sync.take") && Active("sync.give"), "Taken once");
        Click("sync.give");
        SyncRest("give");
        var left = ResumePoint.Parse(CardRecord.Read(Path.Combine(card, ResumePoint.File), ResumePoint.Limit)!)!;
        Check(left is { Song: "music/여름 라디오/01 여름 한낮의 라디오.mp3", Title: "여름 한낮의 라디오", Artist: "오후네시", At: >= 191000 and < 215000, Length: 250, Done: false } && !Read<bool>("playing"), $"Left there {left.Song} {left.At} {left.Length}");

        // The drawer.
        Check(!Active("sync.back"), "No copy yet");
        ui.SetCopy(copy);
        Click("sync.save");
        SyncRest("drawer");
        Check(Directory.EnumerateFiles(copy, "*", SearchOption.AllDirectories).Count() > 20 && !Directory.Exists(Path.Combine(copy, "Trash")), "Copied " + Read<string>("drawerSaid"));
        Click("sync.save");
        SyncRest("drawer again");
        Check(Read<string>("drawerSaid") == "바뀐 것 없음", Read<string>("drawerSaid"));
        File.Delete(Path.Combine(card, "Drawer/2026-12/1223-2114.txt"));
        string asked = "";
        ui.Answer = q => { asked = q; return false; };
        Click("sync.back");
        SyncRest("ask");
        Check(asked.Contains("카드에 없는 것  1개") && !File.Exists(Path.Combine(card, "Drawer/2026-12/1223-2114.txt")), "Asked first: " + asked);
        ui.Answer = _ => true;
        Click("sync.back");
        WaitFor(() => File.Exists(Path.Combine(card, "Drawer/2026-12/1223-2114.txt")), "Back on the card");
        SyncRest("brought back");

        // What was heard on both sides, and the page of the month.
        var there = new HeardMonth(2026, 12);
        void Hear(string path, string title, string artist, int times, int day)
        {
            for (int i = 0; i < times; i++) there.Add(0xd51, path, 0, title, artist, 240, DrawerStore.Minutes(2026, 12, Math.Min(31, day + i % 9 * 2), 20, i));
        }
        Hear("music/여름 라디오/01 여름 한낮의 라디오.mp3", "여름 한낮의 라디오", "오후네시", 23, 1);
        Hear("music/Night Bus/01 Blue Hour.mp3", "Blue Hour", "The Low Tide", 14, 3);
        Hear("music/여름 라디오/02 종이배.mp3", "종이배", "오후네시", 9, 6);
        Hear("music/Night Bus/02 Paper Boats.mp3", "Paper Boats", "The Low Tide", 4, 12);
        Hear("Music/바다 위의 라디오.mp3", "바다 위의 라디오", "파란 오후", 2, 20);
        there.Save(card);
        string mine = Path.Combine(Path.GetDirectoryName(settings)!, "songs");
        Directory.CreateDirectory(mine);
        File.WriteAllText(Path.Combine(mine, "2026-12.tsv"), "#songs 1\n2026-12-10T10:00:00\t190\t40\tPaper Boats\tThe Low Tide\tNight Bus\n");
        Click("sync.heard");
        SyncRest("merged");
        Check(Read<string>("heardSaid").Contains("1달치") && new FolderCard(card).Month(2026, 12)!.Most(5)[3] is { Count: 5, Song.Title: "Paper Boats" }, Read<string>("heardSaid"));
        Both("sync-merged");
        ui.ShowMonth(2026, 12);
        SyncRest("month");
        Both("sync-month");
        ui.SaveMonth(Path.Combine(output, "month-ko.png"));
        Prefs.English = true;
        ui.SaveMonth(Path.Combine(output, "month-en.png"));
        Prefs.English = false;
        Render();
        Click("month.tape");
        SyncRest("tape");
        string tape = File.ReadAllText(Path.Combine(card, "Drawer/Mixtapes/2026년 12월의 노래.m3u8"));
        Check(tape.Contains("#PLAYLIST:2026년 12월의 노래\n#DSI-TAPE:kind=C60") && tape.Contains("../../music/Night Bus/01 Blue Hour.mp3\n") && tape.Split("#EXTINF").Length == 6, tape);
        Click("month.back");
        SyncRest("November");
        Click("month.close");
        Check(!Read<bool>("syncMonth"), "Back");

        MemoPhotos(ui, card);

        // The console over Wi-Fi: this link of a test cannot ask it anything.
        link.Connect("crystal");
        Render();
        Check(Active("sync.card"), "Two cards to choose from");
        Call("SyncTurn", true, null);
        SyncRest("Wi-Fi");
        Check(Active("sync.take"), "The song of the console over Wi-Fi");
        Both("sync-wifi");
        link.Stop();
        Call("SyncTurn", false, card);
        SyncRest("Card again");

        foreach (string id in (Environment.GetEnvironmentVariable("DSI_GALLERY") ?? "").Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            Call("SelectSkin", Read<ThemeBank>("bank").Skins.Single(k => k.Id == id), false);
            Call("SyncLook");
            SyncRest(id);
            Quiet();
            Render("sync-skin-" + id);
        }
        foreach (bool library in new[] { false, true })
        {
            if (ui.LibraryLayout != library) Click("layout");
            foreach (var size in new[] { new Size(884, 562), new Size(1500, 900) })
            {
                ui.ClientSize = size;
                Render();
                Quiet();
                Both($"sync-{(library ? "library" : "deck")}-{size.Width}");
            }
        }
        Console.WriteLine("PASS sync page: plan before anything moves, songs, trash, going on both ways, drawer there and back, months, picture, mixtape");
    }
}
