using System.Globalization;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

// The drawer of the console on the PC: kinds on the left, the notes of a
// month in the middle and the chosen one on the right. The files are read and
// changed by DrawerStore on a worker, and changed only by a button.
internal sealed partial class StudioForm
{
    private const int AllNotes = -1, TrashNotes = 100;
    private static readonly int[] noteKinds = [AllNotes, (int)NoteKind.Memo, (int)NoteKind.Sticky, (int)NoteKind.Paint, (int)NoteKind.Diary,
        (int)NoteKind.Flip, (int)NoteKind.Voice, (int)NoteKind.Photo, (int)NoteKind.Tape, (int)NoteKind.Stamp, TrashNotes];
    private DrawerStore? drawer;
    private List<Note> notes = [], shownNotes = [];
    private readonly int[] noteCounts = new int[noteKinds.Length];
    private List<(string Month, int Count)> noteMonths = [];
    private int noteKind = AllNotes;
    private string noteMonth = "", noteQuery = "";
    private bool notesRead, noteScan, noteGuard, noteLarge;
    private CancellationTokenSource? noteReading, noteWork;
    private string noteLabel = "";
    private (int Done, int All) noteDone;
    private readonly record struct NoteRow(Note Note)
    {
        public override string ToString() => (Note.Head is { Length: > 0 } head ? head : Note.Title) + " " + Note.File;
    }

    // ---- Opening and reading -----------------------------------------------

    private void EnterDrawer()
    {
        if (drawer != null) { if (!notesRead) ReadDrawer(); return; }
        if (noteScan) return;
        if (prefs.Drawer.Length > 0) { UseDrawer(prefs.Drawer, false); return; }
        if (!testing) FindCard();
    }

    // The card of the console, if one is in the PC. Only the name is looked for.
    private void FindCard()
    {
        noteScan = true;
        Task.Run(() =>
        {
            string? found = null;
            try
            {
                foreach (var d in DriveInfo.GetDrives())
                    if (d.DriveType == DriveType.Removable && d.IsReady && Directory.Exists(Path.Combine(d.RootDirectory.FullName, "Drawer")))
                    { found = Path.Combine(d.RootDirectory.FullName, "Drawer"); break; }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            OnUi(() => { noteScan = false; if (found != null && drawer == null) { drawer = new DrawerStore(found); ReadDrawer(); } Invalidate(); });
        });
    }

    private void UseDrawer(string folder, bool chosen)
    {
        noteScan = true;
        Task.Run(() =>
        {
            string? found = null;
            Exception? error = null;
            try { found = DrawerStore.Find(folder); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { error = e; }
            OnUi(() =>
            {
                noteScan = false;
                if (found == null)
                {
                    if (chosen) Notify(error?.Message ?? T("이 폴더에는 서랍이 없습니다.", "There is no drawer in this folder."), 9000);
                    else if (!testing) FindCard();
                    Invalidate();
                    return;
                }
                if (drawer == null || drawer.Root != found) { CloseNote(); ClearThumbs(); notes = []; notesRead = false; noteMonth = ""; }
                drawer = new DrawerStore(found);
                if (chosen && prefs.Drawer != found) { prefs.Drawer = found; Remember(); }
                ReadDrawer();
            });
        });
        Invalidate();
    }

    private void PickDrawer()
    {
        if (!LeaveText()) return;
        if (PickPath(drawer?.Card ?? prefs.Drawer, T("본체의 SD 카드나 백업한 폴더", "The console's SD card or a backup")) is { } path) UseDrawer(path, true);
    }

    private string? PickPath(string from, string title)
    {
        using var dialog = new FolderBrowserDialog { InitialDirectory = Directory.Exists(from) ? from : "", UseDescriptionForTitle = true, Description = title };
        return dialog.ShowDialog(this) == DialogResult.OK ? dialog.SelectedPath : null;
    }

    // First the list, which takes no time, then the words of every text.
    private void ReadDrawer(string[]? select = null)
    {
        if (drawer is not { } store) return;
        noteReading?.Cancel();
        var stop = noteReading = new CancellationTokenSource();
        var token = stop.Token;
        Task.Run(() =>
        {
            try
            {
                var list = store.List(out int problems, token);
                // Until they are read again, the old words serve.
                OnUi(() =>
                {
                    if (stop != noteReading) return;
                    var old = new Dictionary<string, Note>(StringComparer.Ordinal);
                    foreach (var n in notes) old[n.File] = n;
                    foreach (var n in list)
                        if (n.Words == null && old.TryGetValue(n.File, out var o) && o.Size == n.Size) { n.Head = o.Head; n.Words = o.Words; n.Songs = o.Songs; }
                    notes = list;
                    notesRead = true;
                    FilterNotes(select);
                    if (problems > 0) Notify(T($"읽지 못한 폴더가 {problems}개 있습니다.", $"{problems} folders could not be read."), 9000);
                });
                long last = Environment.TickCount64;
                foreach (var n in list)
                {
                    token.ThrowIfCancellationRequested();
                    NoteWords.Fill(store, n);
                    if (Environment.TickCount64 - last < 250) continue;
                    last = Environment.TickCount64;
                    OnUi(() => { if (stop == noteReading) WordsRead(); });
                }
                OnUi(() => { if (stop == noteReading) { noteReading = null; WordsRead(); } });
            }
            catch (OperationCanceledException) { }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                OnUi(() => { if (stop == noteReading) { noteReading = null; DrawerGone(e); } });
            }
        });
        Invalidate();
    }

    private void WordsRead()
    {
        if (noteQuery.Length > 0) FilterNotes();
        else if (FilesShown) fileList.Invalidate();
    }

    private void DrawerGone(Exception e)
    {
        CloseNote();
        notes = [];
        notesRead = false;
        FilterNotes();
        Notify(NoteError(e), 9000);
    }
    private string NoteError(Exception e) => e is DrawerError d && prefs.English ? d.English : e.Message;

    // A card was put in or taken out.
    private void DrawerDevices()
    {
        if (page != Sheet.Drawer || testing || noteWork != null || noteScan) return;
        if (drawer is not { } store) { EnterDrawer(); return; }
        Task.Run(() =>
        {
            bool there = Directory.Exists(store.Root);
            OnUi(() =>
            {
                if (drawer != store || there == notesRead) return;
                if (there) ReadDrawer();
                else DrawerGone(new DrawerError("카드나 폴더가 없어졌습니다. 다시 연결해 주세요.", "The card or folder is gone. Connect it again."));
            });
        });
    }

    // ---- What is shown -----------------------------------------------------

    private static bool InKind(Note n, int kind) => kind == TrashNotes ? n.Trashed : !n.Trashed && (kind == AllNotes ? n.Kind != NoteKind.Stamp : (int)n.Kind == kind);
    private static string MonthOf(Note n) => DrawerStore.Clock(n.Date) is { } d ? d.ToString("yyyy-MM", CultureInfo.InvariantCulture) : "-";
    // Tapes, stamps and the trash have no months.
    private bool ByMonth => noteKind is AllNotes or >= 0 and <= (int)NoteKind.Photo;

    private static bool Found(Note n, string[] words)
    {
        foreach (string w in words)
        {
            if (n.Title.Contains(w, StringComparison.OrdinalIgnoreCase) || n.Artist.Contains(w, StringComparison.OrdinalIgnoreCase) ||
                n.Name.Contains(w, StringComparison.OrdinalIgnoreCase) || n.Words?.Contains(w, StringComparison.OrdinalIgnoreCase) == true) continue;
            if (DrawerStore.Clock(n.Date) is not { } d) return false;
            if (!(d.ToString("yyyy-MM-dd yyyy.MM.dd HH:mm", CultureInfo.InvariantCulture) + $" {d.Month}/{d.Day} {d.Month}월{d.Day}일 {d.Year}년 {d.Month}월 {d.Day}일 " +
                  d.ToString("MMMM d ddd", CultureInfo.InvariantCulture)).Contains(w, StringComparison.OrdinalIgnoreCase)) return false;
        }
        return true;
    }

    private void FilterNotes(string[]? select = null)
    {
        var words = noteQuery.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        var found = words.Length == 0 ? notes : notes.Where(n => Found(n, words)).ToList();
        for (int i = 0; i < noteKinds.Length; i++) noteCounts[i] = found.Count(n => InKind(n, noteKinds[i]));
        var kind = found.Where(n => InKind(n, noteKind)).ToList();
        noteMonths = ByMonth ? kind.GroupBy(MonthOf).Select(g => (g.Key, g.Count())).OrderByDescending(g => g.Key, StringComparer.Ordinal).ToList() : [];
        if (ByMonth && noteMonth.Length > 0)
        {
            if (noteMonths.All(m => m.Month != noteMonth)) noteMonth = "";
            else kind = kind.Where(n => MonthOf(n) == noteMonth).ToList();
        }
        shownNotes = kind;
        ShowNotes(select);
    }

    private void ShowNotes(string[]? select = null)
    {
        var old = (select ?? Picked().Select(n => n.File)).ToHashSet(StringComparer.Ordinal);
        int top = shown is { Page: Sheet.Drawer } was && was.Folder == noteKind + noteMonth ? fileList.TopIndex : 0, at = fileList.SelectedIndex;
        shown = (Sheet.Drawer, noteKind + noteMonth);
        noteGuard = true;
        fileList.BeginUpdate();
        try
        {
            fileList.Items.Clear();
            var rows = new object[shownNotes.Count];
            for (int i = 0; i < rows.Length; i++) rows[i] = new NoteRow(shownNotes[i]);
            fileList.Items.AddRange(rows);
            fileList.Visible = rows.Length > 0 && FilesShown;
            bool any = false;
            for (int i = 0; i < rows.Length; i++)
                if (old.Contains(shownNotes[i].File)) { fileList.SetSelected(i, true); any = true; }
            // Something is always open. After a move, the one that took its place.
            if (!any && rows.Length > 0) fileList.SelectedIndex = Math.Clamp(at, 0, rows.Length - 1);
            RecolorList();
            LayoutFiles();
            if (top > 0 && top < rows.Length) fileList.TopIndex = top;
        }
        finally { fileList.EndUpdate(); noteGuard = false; }
        OpenChosen();
        Invalidate();
    }

    private Note[] Picked() => page == Sheet.Drawer ? fileList.SelectedItems.OfType<NoteRow>().Select(r => r.Note).ToArray() : [];

    private void ChooseKind(int kind)
    {
        if (!LeaveText()) return;
        noteLarge = false;
        noteKind = kind;
        FilterNotes();
        if (fileList.Items.Count > 0) fileList.TopIndex = 0;
    }

    private string MonthLabel(string month) => month switch
    {
        "" => T("모든 달", "All months"),
        "-" => T("날짜 없음", "No date"),
        _ => prefs.English ? DateTime.ParseExact(month, "yyyy-MM", CultureInfo.InvariantCulture).ToString("MMMM yyyy", CultureInfo.InvariantCulture) :
            $"{month[..4]}년 {int.Parse(month.AsSpan(5), CultureInfo.InvariantCulture)}월"
    };
    private void PickMonth()
    {
        if (!LeaveText()) return;
        string[] months = ["", .. noteMonths.Select(m => m.Month)];
        Pick("note.month", [MonthLabel(""), .. noteMonths.Select(m => $"{MonthLabel(m.Month)}   ({m.Count})")], Array.IndexOf(months, noteMonth), i => { noteMonth = months[i]; FilterNotes(); });
    }

    private void SearchNotes()
    {
        if (!LeaveText()) return;
        string before = noteQuery;
        using var dialog = new SearchBox(T("서랍 검색", "Search the drawer"), T("글·노래·날짜", "Text, song or date"), T("확인", "OK"), T("취소", "Cancel"), noteQuery, this);
        dialog.Changed += SetNoteQuery;
        if (dialog.ShowDialog(this) != DialogResult.OK) SetNoteQuery(before);
    }
    internal void SetNoteQuery(string query)
    {
        query = query.Trim();
        if (query == noteQuery || !LeaveText()) return;
        noteQuery = query;
        FilterNotes();
    }

    // ---- Buttons -----------------------------------------------------------

    // One piece of work at a time, on a worker, with a bar and a way to stop it.
    private async Task WorkNotes(string label, Func<CancellationToken, IProgress<(int, int)>, (string Message, string[]? Select)> work, bool reload)
    {
        if (noteWork != null || !LeaveText()) return;
        CloseVoice();
        noteReading?.Cancel();
        noteReading = null;
        using var stop = noteWork = new CancellationTokenSource();
        var token = stop.Token;
        noteLabel = label;
        noteDone = (0, 0);
        var report = new Progress<(int, int)>(p => { if (noteWork == stop) { noteDone = p; Invalidate(); } });
        string[]? select = null;
        Invalidate();
        try
        {
            var (message, chosen) = await Task.Run(() => work(token, report));
            select = chosen;
            if (!IsDisposed && message.Length > 0) Notify(message, 9000);
        }
        catch (OperationCanceledException) { if (!IsDisposed) Notify(T("취소했습니다.", "Cancelled.")); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException or OutOfMemoryException or
            System.Runtime.InteropServices.ExternalException)
        { if (!IsDisposed) Notify(NoteError(e), 9000); }
        finally { noteWork = null; }
        if (closing || IsDisposed) return;
        if (reload) ReadDrawer(select);
        else if (noteReading == null && notes.Any(n => n.Words == null)) ReadDrawer();
        Invalidate();
    }

    private bool Stamping => noteKind == (int)NoteKind.Stamp;
    private string Things(int n) => T($"{n}개", n == 1 ? "1 item" : $"{n} items");

    private void ThrowNotes()
    {
        var chosen = Picked().Where(n => !n.Trashed).Select(n => n.File).ToArray();
        if (drawer is not { } store || chosen.Length == 0) return;
        _ = WorkNotes(T("버리는 중", "Moving to the bin"), (stop, report) =>
        {
            uint now = DrawerStore.Minutes(DateTime.Now);
            int done = 0;
            Exception? why = Each(chosen, stop, report, f => { store.Throw(f, now); done++; });
            if (done == 0 && why != null) throw why;
            return (T($"{Things(done)}를 휴지통으로 옮겼습니다.", $"{Things(done)} moved to the bin.") + Rest(why), null);
        }, true);
    }

    private void PutBackNotes()
    {
        var chosen = Picked().Where(n => n.Trashed).Select(n => n.File).ToArray();
        if (drawer is not { } store || chosen.Length == 0) return;
        _ = WorkNotes(T("되살리는 중", "Putting back"), (stop, report) =>
        {
            int done = 0;
            Exception? why = Each(chosen, stop, report, f => { store.Restore(f); done++; });
            if (done == 0 && why != null) throw why;
            return (T($"{Things(done)}를 제자리로 되돌렸습니다.", $"{Things(done)} put back.") + Rest(why), null);
        }, true);
    }

    private static Exception? Each(string[] files, CancellationToken stop, IProgress<(int, int)> report, Action<string> act)
    {
        Exception? why = null;
        for (int i = 0; i < files.Length; i++)
        {
            stop.ThrowIfCancellationRequested();
            try { act(files[i]); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { why ??= e; }
            if (files.Length > 8) report.Report((i + 1, files.Length));
        }
        return why;
    }
    private string Rest(Exception? why) => why == null ? "" : "  " + NoteError(why);

    private void RenameNote()
    {
        if (drawer is not { } store || Picked() is not [var n] || n.Trashed || !LeaveText()) return;
        string old = n.Kind == NoteKind.Tape && n.Head is { Length: > 0 } title ? title : Path.GetFileNameWithoutExtension(n.Name), typed = old;
        using (var dialog = new SearchBox(T("이름 바꾸기", "Rename"), T("새 이름", "New name"), T("확인", "OK"), T("취소", "Cancel"), old, this))
        {
            dialog.Changed += s => typed = s;
            if (dialog.ShowDialog(this) != DialogResult.OK || typed.Trim() == old) return;
        }
        RenameNote(store, n.File, typed);
    }
    internal void RenameNote(DrawerStore store, string file, string typed) =>
        _ = WorkNotes(T("이름을 바꾸는 중", "Renaming"), (_, _) => ("", [store.Rename(file, typed)]), true);

    // To the drawer of a console on Wi-Fi, a diary page with its words.
    private void SendNotes()
    {
        if (drawer is not { } store || !LeaveText()) return;
        var files = new List<string>();
        foreach (var n in Picked().Where(n => !n.Trashed))
        {
            files.Add(store.Full(n.File));
            if (!DrawerStore.Apart(n.Folder) && DrawerStore.Second(n.File, n.Kind) is { } second && store.Taken(second)) files.Add(store.Full(second));
        }
        if (files.Count == 0) return;
        store.Present();
        QueueForSend(files, files.All(f => TransferPaths.Destination(f, []) == TransferPaths.Drawer) ? "auto" : TransferPaths.Drawer);
    }

    private void CopyNotes()
    {
        var chosen = Picked();
        if (drawer is not { } store || chosen.Length == 0 || !LeaveText()) return;
        if (PickPath(prefs.DrawerCopy, T("복사할 폴더", "Copy to")) is not { } folder) return;
        prefs.DrawerCopy = folder;
        Remember();
        CopyNotes(store, chosen, folder);
    }
    internal void CopyNotes(DrawerStore store, Note[] chosen, string folder)
    {
        bool english = prefs.English;
        var here = music.ToArray();
        _ = WorkNotes(T("복사하는 중", "Copying"), (stop, _) =>
        {
            DrawerCopy.Out(store, chosen, folder, english, s => SongOnPc(store, here, s, true), stop);
            return (T($"{Things(chosen.Length)}를 복사했습니다.  ·  ", $"{Things(chosen.Length)} copied.  ·  ") + folder, null);
        }, false);
    }

    private void BackUpDrawer()
    {
        if (drawer is not { } store || !LeaveText()) return;
        if (PickPath(prefs.DrawerBackup, T("백업을 넣을 폴더", "Where to put the backup")) is not { } folder) return;
        prefs.DrawerBackup = folder;
        Remember();
        BackUpDrawer(store, folder);
    }
    internal void BackUpDrawer(DrawerStore store, string folder) => _ = WorkNotes(T("백업하는 중", "Backing up"), (stop, report) =>
    {
        var (made, files) = DrawerCopy.BackUp(store, folder, DateTime.Now, report, stop);
        return (T($"파일 {files:N0}개를 백업했습니다.  ·  ", $"{files:N0} files backed up.  ·  ") + made, null);
    }, false);

    private void RestoreDrawer()
    {
        if (drawer is not { } store || !LeaveText()) return;
        if (PickPath(prefs.DrawerBackup, T("백업한 폴더 (Drawer 날짜)", "Folder of a backup (Drawer and its date)")) is { } folder) _ = RestoreDrawer(store, folder);
    }
    // Compared first; the user hears what is there before anything is written.
    internal async Task RestoreDrawer(DrawerStore store, string folder)
    {
        RestorePlan? plan = null;
        await WorkNotes(T("백업과 비교하는 중", "Comparing with the backup"), (stop, _) =>
        {
            string from = DrawerStore.Find(folder) ?? throw new DrawerError("이 폴더에는 서랍이 없습니다.", "There is no drawer in this folder.");
            plan = DrawerCopy.Compare(new DrawerStore(from), store, stop);
            return ("", null);
        }, false);
        if (plan is not { } p || closing || IsDisposed) return;
        string trash = p.Trash > 0 ? T($"\n휴지통에 있던 {p.Trash}개는 되돌리지 않습니다.", $"\n{p.Trash} items of the bin are left out.") : "";
        if (p.Missing.Count + p.Changed.Count == 0) { Notify(T("서랍에 이미 모두 있습니다.", "Everything is already in the drawer.")); return; }
        if (p.Missing.Count > 0 && !ShowNotice(T($"서랍에 없는 {p.Missing.Count}개를 백업에서 가져올까요?", $"Bring {p.Missing.Count} missing items back from the backup?") + trash, true)) return;
        bool over = false;
        if (p.Changed.Count > 0)
        {
            string newer = p.Newer > 0 ? T($"이 가운데 {p.Newer}개는 서랍 쪽이 더 새것입니다.\n", $"{p.Newer} of them are newer in the drawer.\n") : "";
            over = ShowNotice(T($"내용이 다른 것이 {p.Changed.Count}개 있습니다.\n{newer}백업에 있는 것으로 바꿀까요?", $"{p.Changed.Count} items differ.\n{newer}Replace them with the backup?"), true);
        }
        if (p.Missing.Count == 0 && !over) return;
        await WorkNotes(T("복원하는 중", "Restoring"), (stop, report) =>
        {
            var (done, failed, why) = DrawerCopy.Apply(p, over, report, stop);
            return (T($"{Things(done)}를 복원했습니다.", $"{Things(done)} restored.") + (failed > 0 ? T($"  {failed}개는 못 했습니다.", $"  {failed} failed.") : "") + Rest(why), null);
        }, true);
    }

    private void AddStamps()
    {
        if (drawer is not { } store || !LeaveText()) return;
        using var dialog = new OpenFileDialog { Multiselect = true, CheckFileExists = true, Filter = T("PNG 그림|*.png", "PNG pictures|*.png") };
        if (dialog.ShowDialog(this) == DialogResult.OK) AddStamps(store, dialog.FileNames);
    }
    internal void AddStamps(DrawerStore store, string[] pictures)
    {
        noteKind = (int)NoteKind.Stamp;
        noteLarge = false;
        _ = WorkNotes(T("도장을 넣는 중", "Adding stamps"), (stop, _) =>
        {
            var (files, why) = DrawerCopy.AddStamps(store, pictures, stop);
            if (files.Count == 0 && why != null) throw why;
            return (T($"도장 {files.Count}개를 넣었습니다.", files.Count == 1 ? "1 stamp added." : $"{files.Count} stamps added.") + Rest(why), files.ToArray());
        }, true);
    }

    // PNG files dropped on the page. True: they were for the drawer.
    private bool DropStamps(string[] files)
    {
        if (page != Sheet.Drawer || mini || drawer is not { } store || files.Length == 0 || !files.All(f => f.EndsWith(".png", StringComparison.OrdinalIgnoreCase))) return false;
        if (ShowNotice(T($"그림 {files.Length}개를 도장으로 넣을까요?", files.Length == 1 ? "Add this picture as a stamp?" : $"Add {files.Length} pictures as stamps?"), true)) AddStamps(store, files);
        return true;
    }

    // ---- Drawing -----------------------------------------------------------

    private readonly record struct NoteParts(RectangleF All, RectangleF Kinds, RectangleF Month, RectangleF List, RectangleF Head, RectangleF View, RectangleF Tools, RectangleF Song);
    private NoteParts Parts()
    {
        var b = Body;
        float top = OneRow ? 51 : 76, x = b.X + 14, y = b.Y + top, w = b.Width - 28, h = b.Height - top - 95;
        float left = MathF.Round(Math.Clamp(w * .19f, 98, 136)), mid = MathF.Round(Math.Clamp(w * .335f, 162, 300));
        bool tools = NoteTools, song = NoteSong;
        float px = noteLarge ? x : x + left + mid + 14, pw = x + w - px, vh = h - 24 - (tools ? 31 : 0) - (song ? 43 : 0);
        return new(R(x, y, w, h), R(x, y, left, h), R(x + left + 7, y, mid, 24), R(x + left + 7, y + 27, mid, h - 27),
            R(px, y, pw, 25), R(px, y + 24, pw, vh), R(px, y + 24 + vh, pw, tools ? 31 : 0), R(px, y + h - (song ? 43 : 0), pw, song ? 43 : 0));
    }

    // The small keys stand beside the title when there is room.
    private bool OneRow => Body.Width >= 690;

    private string KindLabel(int kind) => kind switch
    {
        AllNotes => T("모두", "All"),
        TrashNotes => T("휴지통", "Bin"),
        _ => prefs.English ? new[] { "Notes", "Sticky notes", "Drawings", "Diary", "Flipbooks", "Recordings", "Photos", "Files", "Tapes", "Stamps" }[kind] :
            DrawerCopy.KindName((NoteKind)kind, false)
    };
    private static int KindIcon(int kind) => kind switch { AllNotes => 14, TrashNotes => 25, _ => 15 + kind };

    private void DrawNotes(Canvas c)
    {
        var s = skin;
        var at = Parts();
        float x = at.All.X, w = at.All.Width, r = at.All.Right, y = Body.Top;
        bool idle = noteWork == null, open = drawer != null && notesRead, ready = open && idle && !editing;
        c.Text(T("서랍", "Drawer"), R(x, y + 8, w - 230, 36), s.Ink, 19, true);
        string add = T("+ 도장 넣기", "+ Add stamps"), again = T("새로고침", "Reload"), save = T("백업", "Back up"), back = T("복원", "Restore");
        float a = c.ToolWidth("add", add, 7), f = c.ToolWidth("refresh.files", again, 7), v = c.ToolWidth("backup", save, 7), b = c.ToolWidth("restore", back, 7);
        float tools = x + (OneRow ? fonts.Measure(T("서랍", "Drawer"), 19, true) + 14 : 0);
        float field = OneRow ? Math.Clamp(r - (tools + a + f + b + v) - 14, 150, 350) : Math.Clamp(w * .38f, 162, 350);
        var q = R(r - field, y + 12, field, 28);
        c.Fill(q, Mix(s.Panel, s.Dark ? Color.Black : Color.White, .57));
        c.Frame(q, c.Over("search") ? s.Accent : s.Edge);
        c.Line(q.Left + 1, q.Top + 1, q.Right - 1, q.Top + 1, A(Color.Black, 24));
        using (var pen = new Pen(s.Subtle, 1.45f)) c.G.DrawEllipse(pen, q.X + 8, q.Y + 7, 10, 10);
        c.Line(q.X + 17, q.Y + 16, q.X + 21, q.Y + 20, s.Subtle, 2);
        bool searching = noteQuery.Length > 0;
        c.Text(searching ? noteQuery : T("서랍 검색   Ctrl+F", "Search   Ctrl+F"), R(q.X + 28, q.Y, q.Width - 55, q.Height), searching ? s.Ink : s.Subtle, 12.5f);
        c.Hit("search", T("글·노래·날짜 검색", "Search text, song and date"), q with { Width = q.Width - (searching ? 25 : 0) }, SearchNotes);
        if (searching)
        {
            var close = R(q.Right - 25, q.Top, 25, q.Height);
            c.Mid("×", close, s.Ink, 16, true, "Tahoma");
            c.Hit("clear.filter", T("검색 해제", "Clear search"), close, () => SetNoteQuery(""));
        }
        if (open && !OneRow) c.Right(T($"{shownNotes.Count:N0}개", shownNotes.Count == 1 ? "1 item" : $"{shownNotes.Count:N0} items"), R(x + 90, y + 11, w - field - 101, 29), s.Subtle, 12.5f);

        float row = OneRow ? y + 15 : y + 47;
        if (drawer == null)
            c.Text(T("본체의 SD 카드를 꽂거나 백업한 폴더를 여세요.", "Insert the console's SD card or open a backup."),
                R(tools, row, OneRow ? r - field - 8 - tools : w, 25), s.Subtle, 12.5f);
        else
        {
            c.Key("add", add, R(tools, row, a, 23), AddStamps, false, ready, T("PNG 그림을 본체의 도장함에 넣습니다.", "Put PNG pictures among the console's stamps."), 12);
            c.Key("refresh.files", again, R(tools + a, row, f, 23), () => { if (LeaveText()) { ClearThumbs(); ReadDrawer(); } }, false, idle && !editing, size: 12);
            float right = OneRow ? tools + a + f + b + v : r;
            c.Key("restore", back, R(right - v - b, row, b, 23), RestoreDrawer, false, ready, T("백업에서 되돌립니다.", "Bring things back from a backup."), 12);
            c.Key("backup", save, R(right - v, row, v, 23), BackUpDrawer, false, ready, T("서랍 전체를 PC 폴더에 복사합니다.", "Copy the whole drawer to a folder of this PC."), 12);
        }

        if (!open || (shownNotes.Count == 0 && notes.Count == 0)) DrawNoDrawer(c, at.All);
        else
        {
            if (!noteLarge) { DrawKinds(c, at.Kinds); DrawNoteList(c, at); }
            DrawNote(c, at);
        }

        float bottom = at.All.Bottom + 8;
        if (!idle)
        {
            string count = noteDone.All > 0 ? $"   {noteDone.Done:N0} / {noteDone.All:N0}" : "…";
            c.Text(noteLabel + count, R(x, bottom, w - 252, 30), s.Ink, 12);
            c.Progress(R(r - 240, bottom + 10, 156, 9), noteDone.All > 0 ? (double)noteDone.Done / noteDone.All : 0);
            c.Key("note.stop", T("취소", "Cancel"), R(r - 74, bottom, 74, 29), () => noteWork?.Cancel());
        }
        else
        {
            c.Text(drawer?.Root ?? "", R(x, bottom, w - 162, 30), s.Ink, 12);
            c.Key("change.dir", T("바꾸기", "Change"), R(r - 154, bottom, 75, 29), PickDrawer, false, !noteScan);
            c.Key("open.dir", T("열기", "Open"), R(r - 74, bottom, 74, 29), () => { if (drawer is { } d) { d.Present(); OpenFolder(d.Root); } }, false, open);
        }
        bool trash = noteKind == TrashNotes;
        float by = bottom + 36, bw = Math.Min(138, (w - (trash ? 34 : 40)) / (trash ? 3 : 4));
        c.Line(x, by - 1, r, by - 1, s.Edge);
        c.Line(x, by, r, by, A(Color.White, 95));
        var chosen = open ? Picked() : [];
        var first = R(x, by + 4, bw + 16, 34);
        var second = R(x + bw + 22, by + 7, bw, 28);
        var last = R(r - bw, by + 7, bw, 28);
        string copy = T("PC로 복사", "Copy to PC");
        if (trash)
        {
            c.Key("note.back", T("되살리기", "Put back"), first, PutBackNotes, true, ready && chosen.Length > 0);
            c.Key("note.copy", copy, second, CopyNotes, false, ready && chosen.Length > 0);
        }
        else
        {
            c.Key("note.copy", copy, first, CopyNotes, true, ready && chosen.Length > 0);
            c.Key("note.name", T("이름 바꾸기", "Rename"), second, RenameNote, false, ready && chosen.Length == 1);
            c.Key("note.send", T("보내기에 추가", "Add to Send"), R(x + 2 * bw + 28, by + 7, bw, 28), SendNotes, false, ready && chosen.Length > 0,
                T("Wi-Fi로 보낼 목록에 넣습니다.", "Put on the list to send over Wi-Fi."));
            c.Key("note.throw", T("버리기", "Throw away"), last, ThrowNotes, false, ready && chosen.Length > 0, T("본체의 휴지통으로 옮깁니다.", "Move to the console's bin."));
        }
    }

    private void DrawNoDrawer(Canvas c, RectangleF table)
    {
        var s = skin;
        c.Fill(table, s.Panel);
        c.Frame(table, s.Edge);
        c.Sprite("bot_flow", In(table, 1), R(4, 60, 248, 48));
        var row = R(table.X + 3, table.Y + 3, table.Width - 6, 32);
        c.Fill(row, A(s.Panel, 142));
        c.Icon(14, table.X + 12, table.Y + 8, 22);
        bool busy = noteScan || noteReading != null;
        string prompt = busy ? T("읽는 중…", "Reading…") : drawer == null ? T("서랍 열기", "Open a drawer") :
            notesRead ? T("빈 서랍", "Empty drawer") : T("카드 연결 대기 · 다른 폴더 열기", "Waiting for the card · Open another");
        if (c.Over("empty")) c.Fill(row, A(s.Accent, 34));
        c.Text(prompt, R(table.X + 43, table.Y + 3, table.Width - 50, 32), s.Ink, 13);
        if (!busy) c.Hit("empty", prompt, row, PickDrawer);
    }

    // The colours of a chosen row, the same as in the lists of files.
    private void RowBack(Canvas c, RectangleF area, bool selected, bool odd)
    {
        if(skin.Id=="luna") c.Fill(area,selected?Skin.Hex("316ac5"):Color.White);
        else if(skin.Id=="classicamp") c.Fill(area,selected?Skin.Hex("9ac7f2"):Color.Black);
        else if(selected && skin.Id is ("diner" or "ipod" or "itunes")) c.Grad(area,Mix(skin.Accent,Color.White,.18),skin.Accent);
        else if (selected) c.Sprite("row_sel20", area);
        else c.Fill(area, odd ? Mix(skin.Panel, skin.Background, .38) : skin.Panel);
    }

    private void DrawKinds(Canvas c, RectangleF box)
    {
        var s = skin;
        var inner = In(box, 1);
        RowBack(c, inner, false, false);
        float rowH = Math.Clamp(inner.Height / noteKinds.Length, 17, 25), y = inner.Y;
        for (int i = 0; i < noteKinds.Length; i++)
        {
            int kind = noteKinds[i];
            string key = "kind." + (kind == AllNotes ? "all" : kind == TrashNotes ? "trash" : kind.ToString(CultureInfo.InvariantCulture)), label = KindLabel(kind);
            var row = R(inner.X, y, inner.Width, Math.Min(rowH, inner.Bottom - y));
            bool on = kind == noteKind;
            if (on) RowBack(c, row, true, false);
            else if (c.Over(key)) c.Fill(row, A(s.Accent, 30));
            var ink = on ? s.Select : noteCounts[i] > 0 ? s.Ink : s.Subtle;
            c.Icon(KindIcon(kind), row.X + 4, row.Y + MathF.Round((row.Height - 16) / 2), 16);
            string count = noteCounts[i] > 0 ? noteCounts[i].ToString(CultureInfo.InvariantCulture) : "";
            float cw = count.Length * 7 + 3;
            if (kind == (int)NoteKind.Sticky && fonts.Measure(label, 12, on) > row.Width - 30 - cw) label = T("스티커", "Sticky");
            c.Text(label, R(row.X + 25, row.Y, row.Width - 30 - cw, row.Height), ink, 12, on);
            c.Right(count, R(row.Right - cw - 4, row.Y, cw, row.Height), on ? s.Select : s.Subtle, 11, false, "Tahoma");
            c.Hit(key, label, row, () => ChooseKind(kind));
            y += rowH;
            if (y >= inner.Bottom - 2) break;
        }
        c.Frame(box, s.Edge);
    }

    private void DrawNoteList(Canvas c, NoteParts at)
    {
        c.Combo("note.month", MonthLabel(ByMonth ? noteMonth : ""), at.Month, PickMonth, ByMonth && !editing && noteMonths.Count > 0, 12);
        c.Fill(at.List, skin.Panel);
        RowBack(c, In(at.List, 1), false, false);
        c.Frame(at.List, skin.Edge);
        if (fileList.Items.Count > 0) return;
        string prompt = noteQuery.Length > 0 ? T("검색 결과 없음", "No matches") : T("비어 있음", "Nothing here");
        c.Mid(prompt, R(at.List.X, at.List.Y + 8, at.List.Width, 28), skin.Subtle, 12);
    }

    private string SongCount(int songs) => T($"{songs}곡", songs == 1 ? "1 song" : $"{songs} songs");
    private static string DateText(uint minutes) => DrawerStore.Clock(minutes)?.ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture) ?? "";
    private string LabelOf(Note n)
    {
        if (n.Head is { Length: > 0 } head) return head;
        if (n.Kind is NoteKind.Tape or NoteKind.Stamp or NoteKind.Other) return Path.GetFileNameWithoutExtension(n.Name);
        return n.Title.Length > 0 && n.Pin is 0 or 1 or 6 ? "♪ " + n.Title : n.Title.Length > 0 ? n.Title : DrawerCopy.KindName(n, prefs.English);
    }

    // 0-4, as the console offers them.
    private static readonly Color[] paper = [Color.FromArgb(255, 236, 128), Color.FromArgb(255, 196, 214), Color.FromArgb(180, 224, 250), Color.FromArgb(200, 236, 160), Color.FromArgb(250, 206, 150)];

    private void PaintNote(DrawItemEventArgs e, Note n)
    {
        var old = e.Graphics.Save();
        e.Graphics.TranslateTransform(e.Bounds.X, e.Bounds.Y);
        var c = new Canvas(e.Graphics, skin, fonts, zoom, null, null, null);
        float w = e.Bounds.Width / zoom, h = e.Bounds.Height / zoom;
        bool selected = (e.State & DrawItemState.Selected) != 0;
        RowBack(c, R(0, 0, w, h), selected, e.Index % 2 != 0);
        Color ink = selected ? skin.Select : skin.Ink, sub = selected ? skin.Select : skin.Subtle;
        var box = R(4, MathF.Round((h - 36) / 2), 48, 36);
        if (ThumbOf(n) is { } small)
        {
            var place = R(box.X + (48 - small.Width) / 2, box.Y + (36 - small.Height) / 2, small.Width, small.Height);
            c.Fill(place, Color.White);
            c.Image(small, place, pixel: zoom == MathF.Floor(zoom));
            c.Frame(In(place, -.5f), A(Color.Black, 70), .5f);
        }
        else if (n.Kind == NoteKind.Sticky && n.Name.EndsWith(".txt", StringComparison.OrdinalIgnoreCase))
        {
            var sheet = R(box.X + 9, box.Y + 3, 30, 30);
            c.Fill(R(sheet.X + 1, sheet.Y + 1, 30, 30), A(Color.Black, 50));
            c.Fill(sheet, paper[n.Color % 5]);
            for (int i = 0; i < 3; i++) c.Fill(R(sheet.X + 5, sheet.Y + 8 + 6 * i, i == 2 ? 12 : 20, 1), A(Color.Black, 90));
        }
        else c.Icon(KindIcon((int)n.Kind), box.X + 8, box.Y + 2, 32);
        string kind = n.Kind is NoteKind.Tape or NoteKind.Stamp ? "" : DrawerCopy.KindName(n, prefs.English), date = DateText(n.Trashed ? n.Gone : n.Date);
        if (date.Length == 0) { date = n.Kind == NoteKind.Tape && n.Songs >= 0 ? SongCount(n.Songs) : kind; kind = ""; }
        else if (fonts.Measure(date, 11, false) > w - 62) date = date[..10];
        c.Text(LabelOf(n), date.Length > 0 ? R(58, h / 2 - 18, w - 62, 18) : R(58, 0, w - 62, h), ink, 12.5f);
        c.Text(date, R(58, h / 2 + 1, w - 62, 15), sub, 11);
        if (w > 210 && noteKind is AllNotes or TrashNotes) c.Right(kind, R(160, h / 2 + 1, w - 166, 15), sub, 11);
        if (fileList.Focused && (e.State & DrawItemState.Focus) != 0) c.Frame(In(R(0, 0, w, h), 1), A(ink, 112));
        e.Graphics.Restore(old);
    }

    // ---- Small pictures ----------------------------------------------------

    private readonly Dictionary<string, Bitmap?> thumbs = new(StringComparer.Ordinal);
    private readonly List<Note> thumbWanted = [];
    private readonly HashSet<string> thumbAsked = new(StringComparer.Ordinal);
    private bool thumbRuns;
    private int thumbRound;
    private static string ThumbKey(Note n) => n.File + "|" + n.Size;

    // Rows ask while they are drawn; the last asked is read first.
    private Bitmap? ThumbOf(Note n)
    {
        if (n.Kind is NoteKind.Voice or NoteKind.Tape || n.Kind != NoteKind.Diary && Path.GetExtension(n.Name).ToLowerInvariant() is not (".png" or ".gif" or ".jpg" or ".jpeg")) return null;
        string key = ThumbKey(n);
        if (thumbs.TryGetValue(key, out var ready)) return ready;
        if (drawer is not { } store || !thumbAsked.Add(key)) return null;
        lock (thumbWanted)
        {
            thumbWanted.Add(n);
            if (thumbWanted.Count > 60) { thumbAsked.Remove(ThumbKey(thumbWanted[0])); thumbWanted.RemoveAt(0); }
            if (thumbRuns) return null;
            thumbRuns = true;
        }
        int round = thumbRound;
        Task.Run(() =>
        {
            while (true)
            {
                Note next;
                lock (thumbWanted)
                {
                    if (thumbWanted.Count == 0) { thumbRuns = false; return; }
                    next = thumbWanted[^1];
                    thumbWanted.RemoveAt(thumbWanted.Count - 1);
                }
                Bitmap? small = null;
                try { small = NotePicture.Thumb(store.Full(next.File), next.Making); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or OutOfMemoryException or System.Runtime.InteropServices.ExternalException) { }
                if (OnUi(() => KeepThumb(round, ThumbKey(next), small))) continue;
                small?.Dispose();
                lock (thumbWanted) thumbRuns = false;
                return;
            }
        });
        return null;
    }
    private void KeepThumb(int round, string key, Bitmap? small)
    {
        if (round != thumbRound) { small?.Dispose(); return; }
        if (thumbs.Count >= 600) ClearThumbs();
        if (thumbs.Remove(key, out var old)) old?.Dispose();
        thumbs[key] = small;
        if (page == Sheet.Drawer) fileList.Invalidate();
    }
    private void ClearThumbs()
    {
        thumbRound++;
        lock (thumbWanted) thumbWanted.Clear();
        foreach (var t in thumbs.Values) t?.Dispose();
        thumbs.Clear();
        thumbAsked.Clear();
    }
}
