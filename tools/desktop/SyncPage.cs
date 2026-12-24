using System.Globalization;
using System.Text.Json;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

/// <summary>What the user chose to keep the same as the card. One small file beside the settings.</summary>
internal sealed class SyncChoice
{
    public int Version { get; set; } = 1;
    public List<SyncList> Lists { get; set; } = [];
    public string Drawer { get; set; } = "";    // the copy of the drawer on this PC
    public string Passed { get; set; } = "";    // the offered song that was taken or put away

    internal static SyncChoice Load(string? folder)
    {
        SyncChoice? c = null;
        try
        {
            string path = Path.Combine(folder ?? "", "lists.json");
            if (folder != null && File.Exists(path) && new FileInfo(path).Length < 1 << 20) c = JsonSerializer.Deserialize<SyncChoice>(File.ReadAllBytes(path));
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { }
        if (c is not { Version: 1, Lists: not null }) return new();
        c.Lists.RemoveAll(l => l is not { Path.Length: > 0 });
        c.Drawer ??= "";
        c.Passed ??= "";
        return c;
    }
}

// The page that keeps a card and this PC the same: music, the drawer, what was
// heard, and the song to go on with. The card is in this PC or in the console
// at the other end of the Wi-Fi link; SyncCard hides the difference.
internal sealed partial class StudioForm
{
    private bool syncTab, syncMonth, syncOpen, syncDetails, syncWifi;
    private SyncChoice syncChoice = new();
    private string[] syncRoots = [];
    private string? syncRoot;
    private long syncFree = -1;
    private int syncTop, syncFits, syncLooks;
    private ResumePoint? syncSong;                  // of the card in this PC
    private SyncPlan? syncPlan;
    private CancellationTokenSource? syncWork;
    private string syncLabel = "", syncSaid = "", drawerSaid = "", heardSaid = "";
    private (int Done, int All) syncDone;
    private (long Done, long All) syncPart;
    // A test has no drives. These stand for the cards in this PC.
    internal string[] SyncRoots = [];

    private string? SyncFolder => settingsPath == null ? null : Path.Combine(Path.GetDirectoryName(Path.GetFullPath(settingsPath))!, "sync");
    // SongHistory writes what was heard on this PC there.
    private string SongsFolder => Path.Combine(Path.GetDirectoryName(Path.GetFullPath(settingsPath ?? "."))!, "songs");
    private bool SyncShown => page == Sheet.Devices && SyncPage && !mini;
    private bool SyncThere => syncWifi ? remote.Connected : syncRoot != null;
    private void SyncPaint() { if (SyncShown) Invalidate(Rect(work)); }

    private bool SyncPage => syncTab && !songPage && !usbPage;
    private void OpenSync()
    {
        if (!syncOpen)
        {
            syncOpen = true;
            syncChoice = SyncChoice.Load(SyncFolder);
            MouseWheel += (_, e) => { if (SyncShown && ModifierKeys == Keys.None) SyncScroll(-Math.Sign(e.Delta) * 3); };
            FormClosing += (_, e) => { if (!e.Cancel) syncWork?.Cancel(); };
        }
        usbPage = songPage = false;
        syncTab = true;
        Go(Sheet.Devices);
        SyncLook();
    }
    private void SyncScroll(int rows)
    {
        if (syncMonth) { MonthTurn(Math.Sign(rows)); return; }
        syncTop = Math.Max(0, syncTop + rows);
        SyncPaint();
    }

    // Looks for a card and what it played last. Reads only.
    private void SyncLook()
    {
        if (!syncOpen || syncWork != null) return;
        int look = ++syncLooks;
        Task.Run(() =>
        {
            string[] roots = testing ? SyncRoots : FolderCard.Find();
            var songs = new Dictionary<string, (ResumePoint? Song, long Free)>();
            foreach (string root in roots)
                try { songs[root] = (ResumePoint.FromConsole(root), new DriveInfo(Path.GetPathRoot(Path.GetFullPath(root))!).AvailableFreeSpace); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { songs[root] = (null, -1); }
            OnUi(() =>
            {
                if (look != syncLooks || syncWork != null) return;
                syncRoots = roots;
                string? now = syncRoot != null && roots.Contains(syncRoot) ? syncRoot : roots.FirstOrDefault();
                if (now != syncRoot) SyncForget();
                syncRoot = now;
                if (syncRoot == null && remote.Connected) syncWifi = true;
                else if (syncRoot != null && !remote.Connected) syncWifi = false;
                (syncSong, syncFree) = syncRoot != null && !syncWifi ? songs[syncRoot] : (null, -1);
                SyncPaint();
            });
        });
    }
    private void SyncAgain() { syncPlan = null; syncDetails = false; SyncLook(); if (syncMonth) MonthRead(); }
    private void SyncForget() { syncPlan = null; syncDetails = false; syncTop = 0; syncSaid = drawerSaid = heardSaid = ""; }
    private void SyncTurn(bool wifi, string? root)
    {
        if (wifi == syncWifi && root == syncRoot) return;
        (syncWifi, syncRoot) = (wifi, root);
        SyncForget();
        SyncLook();
    }
    private void PickCard()
    {
        var items = syncRoots.Select(r => (Name: T("카드  ", "Card  ") + r, Root: (string?)r)).ToList();
        if (remote.Connected) items.Add((T("DSi  ·  Wi-Fi", "DSi  ·  Wi-Fi"), null));
        Pick("sync.card", [.. items.Select(i => i.Name)], items.FindIndex(i => syncWifi ? i.Root == null : i.Root == syncRoot),
            i => SyncTurn(items[i].Root == null, items[i].Root ?? syncRoot));
    }
    private void KeepChoice()
    {
        if (SyncFolder is not { } folder) return;
        try { SyncBook.Write(Path.Combine(folder, "lists.json"), syncChoice); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify(T("맞출 목록을 저장하지 못했어요.", "Could not save the list."), 9000); }
    }

    // ---- Work ----------------------------------------------------------------

    private string SyncError(Exception e) => e is CardError c && prefs.English ? c.English : NoteError(e);

    // One piece of work at a time, on a worker. The card is opened first.
    private async Task WorkSync(string label, Func<SyncCard, SyncBook, IProgress<(int, int)>, Action?> job)
    {
        if (syncWork != null || !SyncThere || SyncFolder is not { } folder) return;
        using var stop = syncWork = new CancellationTokenSource();
        syncLabel = label;
        syncDone = (0, 0);
        syncPart = (0, 0);
        var report = new Progress<(int, int)>(p => { if (syncWork == stop) { syncDone = p; syncPart = (0, 0); SyncPaint(); } });
        bool wifi = syncWifi;
        string? root = syncRoot;
        long last = 0;
        Action? done = null;
        SyncPaint();
        try
        {
            done = await Task.Run(() =>
            {
                SyncCard card = wifi ? new LinkCard(link) : new FolderCard(root!);
                card.Stop = stop.Token;
                card.Progress = (now, all) =>
                {
                    if (Environment.TickCount64 - last < 120) return;
                    last = Environment.TickCount64;
                    OnUi(() => { if (syncWork == stop) { syncPart = (now, all); SyncPaint(); } });
                };
                OnUi(() => syncFree = card.Free);
                return job(card, SyncBook.Load(folder, card.Id), report);
            });
        }
        catch (OperationCanceledException) { if (!IsDisposed) Notify(T("멈췄어요. 다음에 이어서 해요.", "Stopped. It goes on the next time.")); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or DeviceError or ArgumentException or NotSupportedException or InvalidDataException)
        {
            if (!IsDisposed) Notify(SyncError(e), 9000);
            if (e is CardError { Gone: true }) syncPlan = null;
        }
        finally { syncWork = null; }
        if (closing || IsDisposed) return;
        done?.Invoke();
        SyncLook();
        SyncPaint();
    }
    private string FailedText(int failed, Exception? why) => failed == 0 ? "" : T($"  ·  {failed}개 실패", $"  ·  {failed} failed") + (why == null ? "" : "  ·  " + SyncError(why));

    internal Task CompareSync() => WorkSync(T("비교하는 중", "Comparing"), (card, book, report) =>
    {
        var plan = SyncMusic.Compare(card, book, [.. syncChoice.Lists], report);
        book.Save();
        return () => { syncPlan = plan; syncTop = 0; syncDetails = plan.Send.Count + plan.Gone.Count + plan.Left.Count > 0; syncSaid = ""; };
    });
    internal Task RunSync()
    {
        if (syncPlan is not { } plan) return CompareSync();
        var song = SongHere();
        return WorkSync(T("보내는 중", "Sending"), (card, book, report) =>
        {
            var r = SyncMusic.Apply(card, book, plan, report);
            if (song != null) { song.Song = SyncMusic.OnCard(book, song.Song) ?? ""; card.Leave(song); }
            string said = T($"{r.Sent}곡 보냄", r.Sent == 1 ? "1 song sent" : $"{r.Sent} songs sent") + (r.Removed > 0 ? T($"  ·  {r.Removed}곡 뺌", $"  ·  {r.Removed} removed") : "") + FailedText(r.Failed, r.Why);
            return () => { syncPlan = null; syncDetails = false; syncTop = 0; syncSaid = DateTime.Now.ToString("HH:mm  ", CultureInfo.InvariantCulture) + said; };
        });
    }

    // ---- The song to go on with -------------------------------------------------

    // The song in the player here. Its path is still the one of this PC.
    private ResumePoint? SongHere() => currentSong is not { } file || player == null || loading ? null : new()
    {
        Song = file, Title = localTitle, Artist = localArtist, At = (uint)Math.Clamp(player.Position.TotalMilliseconds, 0, uint.MaxValue),
        Length = (uint)length.TotalSeconds, When = DrawerStore.Minutes(DateTime.Now)
    };
    private ResumePoint? SongThere() => syncWifi ? remote.Connected && remote.Track.Length > 0 && remote.DurationMs > 0 ?
        new() { Title = remote.Track, Artist = remote.Artist, At = remote.PositionMs, Length = remote.DurationMs / 1000 } : null : syncSong;
    private static string PassKey(ResumePoint s, bool wifi) => wifi ? s.Title + "|" + s.Artist : s.Song + "|" + s.At;
    private ResumePoint? SongOffered() => SongThere() is { } s && PassKey(s, syncWifi) != syncChoice.Passed ? s : null;
    private void PassSong(ResumePoint s) { syncChoice.Passed = PassKey(s, syncWifi); KeepChoice(); }
    private static string Minutes(uint ms) => ms >= 3600000 ? $"{ms / 3600000}:{ms / 60000 % 60:00}:{ms / 1000 % 60:00}" : $"{ms / 60000}:{ms / 1000 % 60:00}";

    // The path decides first, then title and artist, then the name of the file.
    private string? FindHere(SyncBook? book, ResumePoint s, string? root)
    {
        if (book != null && SyncMusic.OnPc(book, s.Song) is { } known) return known;
        bool Is(string a, string b) => a.Length > 0 && string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
        string? found = music.FirstOrDefault(f => tags.TryGetValue(f, out var t) && Is(t.Title, s.Title) && Is(t.Artist, s.Artist) && File.Exists(f)) ??
            (s.Song.Length == 0 ? null : music.FirstOrDefault(f => Is(Path.GetFileName(f), Path.GetFileName(s.Song)) && File.Exists(f)));
        if (found != null || root == null || s.Song.Length == 0) return found;
        string there = Path.Combine(root, s.Song.Replace('/', Path.DirectorySeparatorChar));
        return File.Exists(there) ? there : null;
    }
    private void GoOn(ResumePoint s, string? file)
    {
        if (file == null || !TransferPaths.Audio(file)) { Notify(T("그 노래가 이 PC에 없어요.", "That song is not on this PC.")); return; }
        PlayLocal(file);
        startAt = s.At / 1000.0;
    }
    internal void TakeSong()
    {
        if (SongOffered() is not { } offered) return;
        bool wifi = syncWifi;
        string? root = wifi ? null : syncRoot;
        _ = WorkSync(T("노래를 찾는 중", "Looking for the song"), (card, book, _) =>
        {
            var s = card.Song() ?? offered;
            return () => Try(() => { PassSong(offered); GoOn(s, FindHere(book, s, root)); });
        });
    }
    internal void GiveSong()
    {
        if (SongHere() is not { } s) return;
        PauseLocal();
        _ = WorkSync(T("노래를 넘기는 중", "Handing over the song"), (card, book, _) =>
        {
            s.Song = SyncMusic.OnCard(book, s.Song) ?? "";
            card.Leave(s);
            return () => Notify(T($"DSi에서 이어 들을 수 있어요  ·  {s.Title} {Minutes(s.At)}", $"Ready on the DSi  ·  {s.Title} {Minutes(s.At)}"));
        });
    }

    // ---- The drawer --------------------------------------------------------------

    private bool PickCopy()
    {
        if (PickPath(syncChoice.Drawer.Length > 0 ? Path.GetDirectoryName(syncChoice.Drawer)! : prefs.DrawerBackup, T("서랍을 백업할 폴더", "Folder for the copy of the drawer")) is not { } folder) return false;
        SetCopy(DrawerStore.Find(folder) ?? Path.Combine(folder, "Drawer"));
        return true;
    }
    internal void SetCopy(string folder)
    {
        syncChoice.Drawer = folder;
        drawerSaid = "";
        KeepChoice();
    }
    private void SaveDrawer()
    {
        if (syncChoice.Drawer.Length == 0 && !PickCopy()) return;
        string folder = syncChoice.Drawer;
        _ = WorkSync(T("서랍을 백업하는 중", "Backing up the drawer"), (card, book, report) =>
        {
            Directory.CreateDirectory(folder);
            var r = SyncDrawer.ToPc(card, book, SyncDrawer.Compare(card, book, new DrawerStore(folder), report), report);
            return () => DrawerSays(r, T("새로 백업", "backed up"));
        });
    }
    // The user hears what would go to the card before anything does.
    private async void ReturnDrawer()
    {
        if (syncChoice.Drawer is not { Length: > 0 } folder || !Directory.Exists(folder)) return;
        (int Missing, int Newer, int Both) n = default;
        bool known = false;
        await WorkSync(T("서랍을 비교하는 중", "Comparing the drawer"), (card, book, report) =>
        {
            var plan = SyncDrawer.Compare(card, book, new DrawerStore(folder), report);
            book.Save();
            n = (plan.Count(SyncDrawer.State.OnlyPc), plan.Count(SyncDrawer.State.Pc), plan.Count(SyncDrawer.State.Both));
            known = true;
            return null;
        });
        if (!known || closing) return;
        if (n is (0, 0, 0)) { drawerSaid = T("카드에 다 있어요", "All of it is on the card"); SyncPaint(); return; }
        string ask = T("카드로 되돌릴까요?", "Bring these back to the card?");
        if (n.Missing > 0) ask += "\n" + T($"카드에 없는 것  {n.Missing}개", $"Not on the card  {n.Missing}");
        if (n.Newer > 0) ask += "\n" + T($"PC에서 고친 것  {n.Newer}개", $"Changed on this PC  {n.Newer}");
        if (n.Both > 0) ask += "\n" + T($"양쪽에서 고친 것  {n.Both}개 (둘 다 남겨요)", $"Changed on both  {n.Both} (both are kept)");
        if (!ShowNotice(ask, true)) return;
        await WorkSync(T("서랍을 되돌리는 중", "Bringing the drawer back"), (card, book, report) =>
        {
            var r = SyncDrawer.ToCard(card, book, SyncDrawer.Compare(card, book, new DrawerStore(folder), report), report);
            return () => DrawerSays(r, T("카드로 되돌림", "brought back"));
        });
    }
    private void DrawerSays(SyncDrawer.Result r, string what)
    {
        drawerSaid = r is { Done: 0, Failed: 0, Later: 0 } ? T("바뀐 것 없음", "Nothing changed") : $"{Things(r.Done)} {what}" +
            (r.Twice > 0 ? T($"  ·  {r.Twice}개는 둘 다 남김", $"  ·  {r.Twice} kept twice") : "") +
            (r.Later > 0 ? T($"  ·  그사이 바뀐 {r.Later}개는 다음에", $"  ·  {r.Later} changed meanwhile, next time") : "") + FailedText(r.Failed, r.Why);
        if (drawer is { } store && string.Equals(store.Root, syncChoice.Drawer, StringComparison.OrdinalIgnoreCase) && page == Sheet.Drawer) ReadDrawer();
    }

    // ---- What was heard ------------------------------------------------------------

    // Title and artist of the music here, by the place of each song on the card.
    private Func<string, string, uint, string?> OnCardBy(SyncBook book)
    {
        var there = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var (at, e) in book.Files) there.TryAdd(e.Pc, at);
        var byName = new Dictionary<(string, string), string>();
        foreach (var (file, t) in syncTags) if (t.Title.Length > 0 && there.TryGetValue(file, out var at)) byName.TryAdd((t.Title.ToLowerInvariant(), t.Artist.ToLowerInvariant()), at);
        return (title, artist, _) => byName.GetValueOrDefault((title.ToLowerInvariant(), artist.ToLowerInvariant()));
    }
    private KeyValuePair<string, TrackTags>[] syncTags = [];    // for the worker
    internal Task MergeHeard()
    {
        syncTags = [.. tags];
        return WorkSync(T("들은 기록을 합치는 중", "Merging what was heard"), (card, book, _) =>
        {
            var months = SyncHeard.Merge(card, SyncFolder!, SongsFolder, OnCardBy(book));
            bool counts = card.Counts;
            return () =>
            {
                heardSaid = months.Count == 0 ? T("아직 기록이 없어요", "Nothing recorded yet") : T($"{months.Count}달치를 맞췄어요", months.Count == 1 ? "1 month is the same now" : $"{months.Count} months are the same now");
                if (!counts) heardSaid += T("  ·  DSi에서는 꺼져 있어요", "  ·  Off on the DSi");
                MonthRead();
            };
        });
    }

    // ---- Lists -----------------------------------------------------------------------

    internal void AddSyncList(string path)
    {
        path = Path.GetFullPath(path);
        if (syncChoice.Lists.Any(l => string.Equals(l.Path, path, StringComparison.OrdinalIgnoreCase))) return;
        syncChoice.Lists.Add(new() { Path = path });
        syncPlan = null;
        syncDetails = false;
        syncSaid = "";
        syncTop = Math.Max(0, syncChoice.Lists.Count - Math.Max(1, syncFits));
        KeepChoice();
        SyncPaint();
    }
    private void AddSyncFolder()
    {
        if (PickPath(syncChoice.Lists.LastOrDefault(l => !l.Playlist)?.Path ?? prefs.LastFolder, T("카드에 맞춰 둘 음악 폴더", "Music folder to keep on the card")) is { } folder) AddSyncList(folder);
    }
    private void AddSyncPlaylist()
    {
        using var dialog = new OpenFileDialog { Multiselect = true, CheckFileExists = true, Filter = T("재생 목록|*.m3u8;*.m3u", "Playlists|*.m3u8;*.m3u") };
        if (dialog.ShowDialog(this) == DialogResult.OK) foreach (string f in dialog.FileNames) AddSyncList(f);
    }

    // ---- Drawing -----------------------------------------------------------------------

    private static string Megabytes(long bytes) => bytes >= 1L << 30 ? $"{bytes / (double)(1 << 30):0.0} GB" : bytes >= 1 << 20 ? $"{bytes / (double)(1 << 20):0.0} MB" : $"{Math.Max(bytes > 0 ? 1 : 0, bytes >> 10)} KB";
    private string PlanText(SyncPlan p, SyncList? only = null)
    {
        bool Of(SyncList l) => only == null || l == only;
        int fresh = p.Send.Count(i => i.What == SyncWhat.New && Of(i.List)), changed = p.Send.Count(i => i.What == SyncWhat.Changed && Of(i.List));
        int gone = p.Gone.Count(i => Of(i.List)), leave = p.Gone.Count(i => Of(i.List) && i.List.Remove);
        var parts = new List<string>();
        if (fresh > 0) parts.Add(T($"새 곡 {fresh}", $"New {fresh}"));
        if (changed > 0) parts.Add(T($"바뀐 곡 {changed}", $"Changed {changed}"));
        if (leave > 0) parts.Add(T($"카드에서 뺄 곡 {leave}", $"To remove {leave}"));
        if (gone - leave > 0) parts.Add(T($"PC에 없는 곡 {gone - leave}", $"Not on the PC {gone - leave}"));
        if (only == null && p.Left.Count > 0) parts.Add(T($"못 보내는 것 {p.Left.Count}", $"Skipped {p.Left.Count}"));
        if (parts.Count == 0 && p.Lists.Any(l => Of(l.List))) parts.Add(T("재생 목록만", "Playlist only"));
        if (parts.Count == 0) return T("맞춰져 있어요", "Up to date");
        return string.Join("  ·  ", parts) + (only == null && p.Bytes > 0 ? "  ·  " + Megabytes(p.Bytes) : "");
    }

    private void DrawSync(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        float r = x + w, end = Body.Bottom - 12;
        bool idle = syncWork == null, there = SyncThere, ready = idle && there;
        DrawConnectionStrip(c, R(x, y, w, 58 * h), there ? syncWifi ? T("DSi 연결됨", "DSi connected") : T("카드 연결됨", "Card connected") : T("카드나 DSi 대기 중", "Waiting for a card or the DSi"),
            there ? syncWifi ? T("Wi-Fi로 맞춰요.", "Over the Wi-Fi link.") : T("PC에 꽂은 카드  ", "Card in this PC  ") + syncRoot :
            T("카드를 PC에 꽂거나 Wi-Fi로 연결하세요.", "Insert the card or connect over Wi-Fi."),
            there && syncFree is >= 0 and < long.MaxValue ? Megabytes(syncFree) : "—", T("남은 공간", "FREE SPACE"), there);
        float top = y + 58 * h + 9;
        if (syncMonth) { DrawMonth(c, R(x, top, w, end - top), ready); return; }

        c.Text(T("음악", "Music"), R(x, top, 60, 26), s.Ink, 13, true);
        string folder = T("+ 폴더", "+ Folder"), playlist = T("+ 재생 목록", "+ Playlist");
        c.Key("sync.playlist", playlist, R(r - 96, top, 96, 26), AddSyncPlaylist, false, idle, size: 12);
        c.Key("sync.folder", folder, R(r - 180, top, 80, 26), AddSyncFolder, false, idle, size: 12);
        if (syncRoots.Length + (remote.Connected ? 1 : 0) > 1)
            c.Combo("sync.card", syncWifi ? "DSi  ·  Wi-Fi" : T("카드  ", "Card  ") + syncRoot, R(x + 62, top, Math.Min(190, w - 256), 26), PickCard, idle, 12);

        float low = end - 3 * 35 - 8, sum = low - 37;
        var box = R(x, top + 31, w, sum - top - 38);
        if (syncDetails && syncPlan != null) DrawPlan(c, box, syncPlan);
        else DrawLists(c, box, idle);

        if (!idle)
        {
            double part = syncPart.All > 0 ? (double)syncPart.Done / syncPart.All : 0;
            string count = syncDone.All > 0 ? $"   {syncDone.Done:N0} / {syncDone.All:N0}" : "…";
            c.Text(syncLabel + count, R(x, sum, w - 252, 30), s.Ink, 12.5f);
            c.Progress(R(r - 240, sum + 10, 156, 9), syncDone.All > 0 ? Math.Min(1, (syncDone.Done + part) / syncDone.All) : part);
            c.Key("sync.stop", T("멈추기", "Stop"), R(r - 74, sum, 74, 30), () => syncWork?.Cancel());
        }
        else
        {
            int kinds = syncChoice.Lists.Count;
            string said = syncPlan != null ? PlanText(syncPlan) : syncSaid.Length > 0 ? syncSaid : kinds > 0 ? T($"목록 {kinds}개", kinds == 1 ? "1 list" : $"{kinds} lists") : "";
            bool more = syncPlan != null && syncPlan.Send.Count + syncPlan.Gone.Count + syncPlan.Left.Count > 0;
            c.Text(said, R(x, sum, w - (more ? 202 : 118), 30), syncPlan != null || syncSaid.Length > 0 ? s.Ink : s.Subtle, 12.5f);
            if (more) c.Key("sync.more", syncDetails ? T("목록", "Lists") : T("자세히", "Details"), R(r - 194, sum, 76, 30), () => { syncDetails = !syncDetails; syncTop = 0; });
            bool nothing = syncPlan is { Empty: true };
            c.Key("sync.go", syncPlan == null || nothing ? T("비교", "Compare") : T("맞추기", "Sync"), R(r - 112, sum, 112, 30),
                () => { if (syncPlan is null or { Empty: true }) _ = CompareSync(); else _ = RunSync(); }, syncPlan != null && !nothing, ready && kinds > 0);
        }
        c.Line(x, low, r, low, s.Edge);
        c.Line(x, low + 1, r, low + 1, A(Color.White, s.Dark ? 24 : 95));

        // Three rows: the song, the drawer, what was heard.
        const float label = 76, high = 29;
        float a = low + 7, k2 = Math.Min(122, w * .22f), k1 = Math.Min(122, w * .22f), tx = x + label;
        RectangleF Right(float row, int i) => i == 0 ? R(r - k1, row, k1, high) : R(r - k1 - 6 - k2, row, k2, high);
        void Row(float row, string name, string text, bool strong, bool two = true)
        {
            c.Text(name, R(x, row, label - 4, high), s.Ink, 13, true);
            c.Text(text, R(tx, row, r - tx - k1 - (two ? k2 + 6 : 0) - 10, high), strong ? s.Ink : s.Subtle, 12.5f);
        }
        var offer = SongOffered();
        Row(a, T("이어 듣기", "Go on"), offer != null ? "♪ " + offer.Title + (offer.Artist.Length > 0 ? "  ·  " + offer.Artist : "") :
            there ? T("DSi에서 듣던 곡 없음", "No song from the DSi") : "—", offer != null);
        c.Key("sync.take", offer != null ? T($"{Minutes(offer.At)}부터 듣기", $"Play from {Minutes(offer.At)}") : T("여기서 이어 듣기", "Play here"), Right(a, 1), TakeSong, offer != null, ready && offer != null, size: 12,
            tip: T("DSi에서 듣던 곡을 그 자리부터 들어요.", "Go on where the DSi stopped."));
        c.Key("sync.give", T("DSi로 넘기기", "To the DSi"), Right(a, 0), GiveSong, false, ready && currentSong != null && !loading, size: 12,
            tip: T("지금 듣는 곡을 DSi에서 이어 들어요.", "Go on with this song on the DSi."));

        a += 35;
        string copy = syncChoice.Drawer;
        Row(a, T("서랍", "Drawer"), drawerSaid.Length > 0 ? drawerSaid : copy.Length > 0 ? copy : T("백업한 적 없음", "No backup yet"), drawerSaid.Length > 0);
        if (copy.Length > 0 && idle) c.Hit("sync.copy", T("백업 폴더 바꾸기", "Change the backup folder"), R(tx, a, r - tx - k1 - k2 - 16, high), () => PickCopy());
        c.Key("sync.save", T("PC로 백업", "Back up"), Right(a, 1), SaveDrawer, false, ready, size: 12, tip: T("새 글·그림·녹음만 PC로 가져와요.", "Only new notes, drawings and recordings."));
        c.Key("sync.back", T("카드로 되돌리기", "Bring back"), Right(a, 0), ReturnDrawer, false, ready && copy.Length > 0, size: 12);

        a += 35;
        Row(a, T("들은 노래", "Heard"), heardSaid.Length > 0 ? heardSaid : MonthText(), heardSaid.Length > 0);
        c.Key("sync.heard", T("기록 합치기", "Merge"), Right(a, 1), () => _ = MergeHeard(), false, ready, size: 12, tip: T("DSi와 PC에서 들은 횟수를 합쳐요.", "Counts from the DSi and this PC together."));
        c.Key("sync.month", T("이달의 노래", "Songs of the month"), Right(a, 0), OpenMonth, false, idle, size: 12);
    }

    private void DrawLists(Canvas c, RectangleF box, bool idle)
    {
        var s = skin;
        c.Fill(box, s.Panel);
        var inner = In(box, 1);
        var lists = syncChoice.Lists;
        const float high = 38;
        syncFits = Math.Max(1, (int)(inner.Height / high));
        syncTop = Math.Clamp(syncTop, 0, Math.Max(0, lists.Count - syncFits));
        RowBack(c, inner, false, false);
        if (lists.Count == 0)
        {
            string prompt = T("맞춰 둘 폴더나 재생 목록 넣기", "Add a folder or playlist to keep the same");
            var row = R(inner.X, inner.Y, inner.Width, 34);
            if (c.Over("sync.first")) c.Fill(row, A(s.Accent, 34));
            c.Icon(13, row.X + 10, row.Y + 7, 20);
            c.Text(prompt, R(row.X + 40, row.Y, row.Width - 46, 34), s.Ink, 13);
            c.Hit("sync.first", prompt, row, AddSyncFolder);
        }
        for (int i = syncTop; i < Math.Min(lists.Count, syncTop + syncFits); i++)
        {
            var list = lists[i];
            var row = R(inner.X, inner.Y + (i - syncTop) * high, inner.Width, high);
            RowBack(c, row, false, i % 2 != 0);
            float check = prefs.English ? 128 : 100, tx = row.X + 36, tw = row.Width - 36 - check - 34;
            c.Icon(list.Playlist ? 23 : 13, row.X + 9, row.Y + 9, 20);
            c.Text(list.Name, R(tx, row.Y + 2, tw, 18), s.Ink, 12.5f, true);
            c.Text(syncPlan != null ? PlanText(syncPlan, list) : list.Path, R(tx, row.Y + 19, tw, 16), syncPlan != null ? s.Ink : s.Subtle, 11.5f);
            if (!idle) continue;
            c.Check($"sync.remove.{i}", T("없앤 곡 빼기", "Remove gone songs"), R(row.Right - check - 32, row.Y + 8, check + 2, 22), () => { list.Remove = !list.Remove; KeepChoice(); }, list.Remove,
                T("PC의 목록에서 없앤 곡을 카드의 휴지통 폴더로 옮겨요.", "Songs gone from this list move to the trash folder of the card."));
            var close = R(row.Right - 28, row.Y + 8, 22, 22);
            if (c.Over($"sync.drop.{i}")) c.Fill(close, A(s.Accent, 34));
            c.Mid("×", close, s.Ink, 16, true, "Tahoma");
            c.Hit($"sync.drop.{i}", T("목록에서 빼기 (카드의 곡은 그대로)", "Take off the list (songs stay on the card)"), close, () =>
            {
                syncChoice.Lists.Remove(list);
                syncPlan = null;
                syncDetails = false;
                KeepChoice();
            });
        }
        Rest(c, box, lists.Count);
    }

    // What the plan would do, one line each.
    private void DrawPlan(Canvas c, RectangleF box, SyncPlan plan)
    {
        var s = skin;
        c.Fill(box, s.Panel);
        var inner = In(box, 1);
        const float high = 20;
        int all = plan.Send.Count + plan.Gone.Count + plan.Left.Count;
        syncFits = Math.Max(1, (int)(inner.Height / high));
        syncTop = Math.Clamp(syncTop, 0, Math.Max(0, all - syncFits));
        RowBack(c, inner, false, false);
        for (int i = syncTop; i < Math.Min(all, syncTop + syncFits); i++)
        {
            var row = R(inner.X, inner.Y + (i - syncTop) * high, inner.Width, high);
            RowBack(c, row, false, i % 2 != 0);
            string what, name, size = "";
            var ink = s.Ink;
            if (i < plan.Send.Count)
            {
                var item = plan.Send[i];
                (what, name, size) = (item.What == SyncWhat.New ? T("새 곡", "New") : T("바뀜", "Changed"), item.Card, Megabytes(item.Size));
            }
            else if (i < plan.Send.Count + plan.Gone.Count)
            {
                var item = plan.Gone[i - plan.Send.Count];
                (what, name) = (item.List.Remove ? T("빼기", "Remove") : T("PC에 없음", "Not on PC"), item.Card);
                if (!item.List.Remove) ink = s.Subtle;
            }
            else
            {
                var (file, ko, en) = plan.Left[i - plan.Send.Count - plan.Gone.Count];
                (what, name) = (T("못 보냄", "Skipped"), Path.GetFileName(file) + "  ·  " + T(ko, en));
                ink = s.Subtle;
            }
            c.Text(what, R(row.X + 8, row.Y, 66, high), ink, 12, true);
            c.Text(name, R(row.X + 78, row.Y, row.Width - 78 - 78, high), ink, 12);
            c.Right(size, R(row.Right - 82, row.Y, 66, high), s.Subtle, 11.5f, false, "Tahoma");
        }
        Rest(c, box, all);
    }

    // A thin mark at the edge for what does not fit. The wheel moves it.
    private void Rest(Canvas c, RectangleF box, int all)
    {
        if (all > syncFits)
        {
            float high = Math.Max(14, (box.Height - 4) * syncFits / all), at = (box.Height - 4 - high) * syncTop / Math.Max(1, all - syncFits);
            c.Fill(R(box.Right - 6, box.Y + 2, 4, box.Height - 4), A(skin.Ink, 24));
            c.Fill(R(box.Right - 6, box.Y + 2 + at, 4, high), A(skin.Ink, 120));
        }
        c.Frame(box, skin.Edge);
    }
}
