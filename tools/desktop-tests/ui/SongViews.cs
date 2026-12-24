using System.Drawing.Imaging;
using DSiMusic;
using DsiMusic.Desktop;

// The page "Now playing" in the real window, with a pretended player and a
// pretended DSi. What this PC is really playing is never looked at.
internal static partial class Program
{
    private sealed class PretendedPlayers : IPcPlayers
    {
        public PlayedState? Now { get; set; }
        public readonly List<SongCommand> Done = [];
        public bool Closed;
        public void Do(SongCommand command) => Done.Add(command);
        public void Dispose() => Closed = true;
    }
    private static TextBox Slip => Read<TextBox>("slipBox");
    private static void Steps(Func<bool> until, string what) => WaitFor(() =>
    {
        Call("SongTick", Read<System.Diagnostics.Stopwatch>("clock").ElapsedMilliseconds);
        return until();
    }, what);
    private static byte[] SleevePng(string skin)
    {
        using var bank = new ThemeBank();
        bank.Set(skin);
        using var big = new Bitmap(320, 320);
        using (var g = Graphics.FromImage(big))
        {
            g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.Half;
            g.DrawImage(bank.Current.Cover, 0, 0, 320, 320);
        }
        using var file = new MemoryStream();
        big.Save(file, ImageFormat.Png);
        return file.ToArray();
    }

    private static void SongPage(TestLink link, string temp)
    {
        new Preferences { LastPage = Sheet.Devices, Motion = false }.Write(settings);
        string words = Directory.CreateDirectory(Path.Combine(temp, "가사")).FullName;
        File.WriteAllText(Path.Combine(words, "파란 오후 - 여름의 시작.lrc"), "[00:01.00]버스 창에 기대\n[03:01.00]다시 여름\n");
        PretendedPlayers? pc = null;
        var cable = new PretendedCable();
        using var ui = Open(link);
        ui.PlayersFrom = () => pc = new();
        ui.RoadsFrom = () => cable;
        bool Dsi(Func<PretendedDsi, bool> ask) { lock (cable.Dsi) return ask(cable.Dsi); }

        // Off at first: nothing is looked at and nothing is sent.
        Click("device.song");
        Check(!Prefs.SongLink && !Prefs.SongHistory && pc == null && Read<object?>("songLink") == null, "Off at first");
        Check(Slip.Visible && !Active("slip.stick") && !Active("refresh") && !Active("usb.start"), "Page of the song");
        Render("song-off");
        Click("device.usb");
        Check(!Slip.Visible && Active("usb.auto"), "The slip belongs to one page");
        Click("device.wifi");
        Check(Active("settings.wifi"), "Wi-Fi page");
        Click("device.song");

        Click("song.send");
        Check(Prefs.SongLink && pc != null && Preferences.Read(settings).SongLink, "Switched on and kept");
        Steps(() => Read<SongLink?>("songLink")?.State == SongLinkState.Searching, "Searching");
        Render("song-waiting");
        cable.Plugged = cable.Refuses = true;
        Read<SongLink>("songLink").LookNow();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Refused, "Refused");
        Render("song-refused");
        cable.Refuses = false;
        Read<SongLink>("songLink").LookNow();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Linked, "Linked");
        Render("song-linked");

        // A song with its cover, and words from the folder of the user.
        Prefs.LyricFolder = words;
        var song = new PlayedSong("web", "Browser", "여름의 시작 (Official Video)", "파란 오후 - Topic", "", SleevePng("berry"));
        pc!.Now = new(song, SongStatus.Playing, SongCan.Seek | SongCan.Next | SongCan.Pause, 1, 62000, 196000);
        Steps(() => Dsi(d => d.Has(4) && d.Has(5) && d.Has(3)), "The song on the DSi");
        Check(Dsi(d => d.Songs[^1] == "여름의 시작 (Official Video)|파란 오후 - Topic||Browser" && d.Objects[5].Data.Length > 20 && d.Objects[4].Data.Length == 18436),
            "Title as the player says it, words found without the additions");
        Steps(() => Read<SongLink>("songLink").Progress >= 1, "All of it");
        // A place that does not move, for the same picture each time.
        pc.Now = pc.Now with { Status = SongStatus.Playing, Stamp = 2, Rate = .1 };
        Steps(() => true, "Still");
        Render("song-playing");
        cable.Tell(d => d.Say(4));
        cable.Tell(d => d.Seek(30000));
        Steps(() => pc.Done.Count == 2, "Wishes of the DSi");
        Check(pc.Done[0].Kind == ReplyKind.Pause && pc.Done[1] == new SongCommand(ReplyKind.Seek, 30000), "Pause and seek");
        List<SongCommand> volume = [];
        ui.VolumeFrom = volume.Add;
        cable.Tell(d => d.Say(10, 254));
        cable.Tell(d => d.Say(11));
        Steps(() => volume.Count == 2, "Volume of the PC");
        Check(volume[0].Steps == -2 && volume[1].Kind == ReplyKind.Mute && pc.Done.Count == 2, "Two steps down and mute, not for the player");

        // The slip: five colours, typing without shortcuts, sticking, answers.
        for (int i = 4; i >= 0; i--) Click("slip." + i);
        Click("slip.2");
        Check(Prefs.SlipColor == 2 && Slip.BackColor == Color.FromArgb(180, 224, 250), "Paper");
        Slip.Focus();
        if (Slip.Focused)
        {
            object?[] space = [new Message(), Keys.Space];
            Check(!(bool)typeof(StudioForm).GetMethod("ProcessCmdKey", Private)!.Invoke(form, space)!, "A space is a letter here");
            Key(Keys.Escape);
            Check(!Slip.Focused, "Escape leaves the slip");
            Slip.Focus();
            Click("slip.2");
            Check(!Slip.Focused, "A click beside the slip ends typing");
            Slip.Focus();
            Key(Keys.Tab);
            Check(!Slip.Focused && Read<string?>("focus") == "song.history", "On to the next key");
            Slip.Focus();
            Key(Keys.Tab | Keys.Shift);
            Check(!Slip.Focused && Read<string?>("focus") == "slip.4", "And back to the colours");
            Key(Keys.Escape);
        }
        Slip.Text = new string('가', 134);
        Render();
        Check(!Active("slip.stick"), "Too long for one note");
        Slip.Text = "저녁에 전화하기\r\n우산 챙기기";
        Render("song-note");
        Click("slip.stick");
        Steps(() => Dsi(d => d.Notes.Count == 1) && Slip.TextLength == 0, "The note");
        Check(Dsi(d => d.Notes[0] == (2, "저녁에 전화하기\n우산 챙기기")) && Read<string>("status").Contains("붙였어요"), "The note over there");
        cable.Dsi.RefusesNotes = true;
        Slip.Text = "두 번째";
        Render();
        Click("slip.stick");
        Steps(() => Read<string>("status").Contains("받지 않았어요"), "Refused note");
        Check(Slip.Text == "두 번째", "A note that was not taken stays");
        Quiet();

        // History: its own switch, its own file, and away again.
        Click("song.history");
        Check(Prefs.SongHistory && !Active("song.forget"), "History on, nothing in it");
        Call("KeepSong", new SongHistory.Entry(new(2026, 12, 23, 21, 0, 0), 120, 196, song.Title, song.Artist, ""));
        Render("song-history");
        Check(Active("song.forget") && File.Exists(Path.Combine(temp, "songs", "2026-12.tsv")), "One file for the month");
        ui.Answer = _ => false;
        Click("song.forget");
        Check(Active("song.forget"), "Asked first");
        ui.Answer = _ => true;
        Click("song.forget");
        Check(!Active("song.forget") && !File.Exists(Path.Combine(temp, "songs", "2026-12.tsv")), "History deleted");
        // Merged with a card on the page beside this one: the song counts there, and its part here goes with the history.
        string months = Path.Combine(temp, "sync"), card = Directory.CreateDirectory(Path.Combine(temp, "card", "_dsimusic")).Parent!.FullName, songs = Path.Combine(temp, "songs");
        var before = new HeardMonth(2026, 12);
        before.Add(7, "music/a.mp3", 0, "On the DSi", "X", 100, DrawerStore.Minutes(2026, 12, 1, 8, 0));
        before.Save(months);
        for (int i = 0; i < 3; i++) Call("KeepSong", new SongHistory.Entry(new(2026, 12, 23, 21, i, 0), 120, 196, song.Title, song.Artist, ""));
        SyncHeard.Merge(new FolderCard(card), months, songs, (_, _, _) => null);
        Check(HeardMonth.Load(months, 2026, 12)!.Most(9) is [{ Count: 3 } first, { Count: 1 }] && first.Song.Title == song.Title, "The history feeds the songs of the month");
        uint side = HeardSwitch.Load(months).Me;
        Render(null);
        Click("song.forget");
        Steps(() => Read<string>("status").Contains("다음에 합칠 때"), "What comes later is said");
        Check(HeardMonth.Load(months, 2026, 12)!.Songs is [{ Title: "On the DSi" }] && HeardMonth.Load(card, 2026, 12)!.Songs.Count == 2, "Only this PC's part goes, on the card later");
        Call("KeepSong", new SongHistory.Entry(new(2026, 12, 24, 9, 0, 0), 120, 196, song.Title, song.Artist, ""));
        SyncHeard.Merge(new FolderCard(card), months, songs, (_, _, _) => null);
        Check(HeardSwitch.Load(months).Me != side && HeardMonth.Load(card, 2026, 12)! is { Songs: [{ Count: 1 }, { Count: 1 }], Gone.Count: 1 } &&
            HeardMonth.Load(months, 2026, 12)!.Most(9) is [{ Count: 1 }, { Count: 1 }], "The deleted part went from the card, new songs count");
        Render(null);
        Click("song.forget");
        Click("song.history");
        Check(!Prefs.SongHistory && pc.Closed == false, "The song is still sent");
        Quiet();

        // Every skin in both languages, sizes and layouts.
        Slip.Text = "저녁에 전화하기";
        foreach (string id in skins)
            foreach (bool english in new[] { false, true })
            {
                Prefs.English = english;
                Read<ThemeBank>("bank").Set(id);
                Call("LayoutDesk");
                Render($"song-{id}{(english ? "-en" : "")}");
                form.ClientSize = new Size(850, 536);
                Render(id is "crystal" or "metro" ? $"song-{id}-small{(english ? "-en" : "")}" : null);
                form.ClientSize = new Size(1060, 660);
            }
        Prefs.English = false;
        Read<ThemeBank>("bank").Set("crystal");
        Prefs.Blur = Read<ThemeBank>("bank").Blur = false;
        Call("LayoutDesk");
        Render("song-sharp");
        Prefs.Blur = Read<ThemeBank>("bank").Blur = true;
        Call("ToggleLayout");
        foreach (string id in new[] { "crystal", "matte", "luna", "itunes" })
        {
            Read<ThemeBank>("bank").Set(id);
            Call("LayoutDesk");
            Check(Active("device.song"), "Library layout");
            Render("song-library-" + id);
        }
        Read<ThemeBank>("bank").Set("crystal");
        Call("ToggleLayout");

        // Pulled, and off again with a goodbye.
        cable.Pull();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Searching, "Pulled");
        cable.Plugged = true;
        Read<SongLink>("songLink").LookNow();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Linked, "Back");
        cable.Pull();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Searching, "Pulled again");

        // The same song over Wi-Fi, by the same switch. The page tells which way it goes.
        void Air(Func<bool> until, string what) => Steps(() => { link.Turns(60); return until(); }, what);
        link.Connect("crystal");
        Read<SongLink>("songLink").LookNow();
        Air(() => Read<SongLink>("songLink").Progress >= 1 && link.Dsi.Has(4) && link.Dsi.Has(5), "All of it over Wi-Fi");
        Check(Read<SongLink>("songLink").OnAir && link.Dsi.Songs[^1].StartsWith("여름의 시작"), "On air");
        Render("song-air");
        link.Report(link.View with { Busy = true });
        Render("song-air-files");
        Prefs.English = true;
        Render("song-air-files-en");
        link.Report(link.View with { Busy = false });
        Render("song-air-en");
        Prefs.English = false;
        cable.Plugged = true;
        Read<SongLink>("songLink").LookNow();
        Air(() => Read<SongLink>("songLink") is { State: SongLinkState.Linked, OnAir: false } && link.Dsi.Log[^1].Kind == 7, "The cable comes first");
        cable.Pull();
        Steps(() => Read<SongLink>("songLink").State != SongLinkState.Linked || Read<SongLink>("songLink").OnAir, "Without the cable");
        foreach (var (status, state) in new[] { ((byte)2, SongLinkState.Old), ((byte)8, SongLinkState.Full) })
        {
            link.Leave();
            link.Refuses = status;
            Steps(() => Read<SongLink>("songLink").State == SongLinkState.Searching, "No road");
            link.Connect("crystal");
            Read<SongLink>("songLink").LookNow();
            Air(() => Read<SongLink>("songLink").State == state, "Refused over Wi-Fi " + state);
            Render("song-air-" + state.ToString().ToLowerInvariant());
            Prefs.English = true;
            Render($"song-air-{state.ToString().ToLowerInvariant()}-en");
            Prefs.English = false;
        }
        link.Leave();
        link.Refuses = 0;
        cable.Plugged = true;
        Read<SongLink>("songLink").LookNow();
        Steps(() => Read<SongLink>("songLink").State == SongLinkState.Linked, "Back on the cable");
        Click("song.send");
        Check(!Prefs.SongLink && Read<object?>("songLink") == null && pc.Closed && Dsi(d => d.Log[^1].Kind == 7), "Off with BYE");
        Click("nav.Themes");
        Check(!Slip.Visible, "No slip on the other pages");
        // A Windows before 1809 has no such page, and the others are as wide as before.
        ui.SongSupported = false;
        Call("DevicePage", false);
        Render("song-old-windows");
        Check(!Active("device.song") && Active("device.usb") && Active("device.sync") && Active("device.wifi"), "Not on an old Windows");
        Console.WriteLine("PASS song page: off at first, waiting, refused, linked, song with words and cover, wishes, notes, history, all skins in two languages, both layouts");
    }
}
