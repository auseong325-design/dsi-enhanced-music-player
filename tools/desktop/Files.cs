using System.Diagnostics;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private readonly ListBox fileList = new TrackList();
    private readonly List<string> send = [], convert = [], converted = [];
    private readonly record struct Row(string Path, string Label, string Detail, string Size, RemoteEntry? Entry = null)
    {
        // The list box stores this text per row; also read by screen readers.
        public override string ToString() => Label;
    }
    private readonly HashSet<string> photoResults = new(StringComparer.OrdinalIgnoreCase);
    private string destination = "auto";
    private string? conversionSummary;
    private string conversionText = "";
    private CancellationTokenSource? converting;
    private bool closeAfterConversion;

    private sealed class TrackList : ListBox
    {
        public TrackList()
        {
            DrawMode = DrawMode.OwnerDrawFixed;
            IntegralHeight = false;
            BorderStyle = BorderStyle.None;
            SelectionMode = SelectionMode.MultiExtended;
            AccessibleName = Brand.Name;
            AllowDrop = true;
            SetStyle(ControlStyles.OptimizedDoubleBuffer, true);
        }

        // Retain the native scrollbar hit testing, keyboard and accessibility.
        protected override void WndProc(ref Message m)
        {
            base.WndProc(ref m);
            if(m.Msg is not (0x85 or 0xf or 0x115 or 0x20a) || !IsHandleCreated ||
                Parent is not StudioForm desk || Width<=ClientSize.Width || Items.Count==0) return;
            PaintRail(desk,Handle,Width,ClientSize.Width,Height,TopIndex,Math.Max(1,ClientSize.Height/ItemHeight),Items.Count);
        }
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern nint GetWindowDC(nint handle);
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern int ReleaseDC(nint handle,nint dc);

    // The skinned scroll bar over the native one at the right edge of a window.
    private static void PaintRail(StudioForm desk,nint window,int width,int x,int height,int first,int rows,int count)
    {
        int side=width-x;
        if(height<=3*side) return;
        nint dc=GetWindowDC(window);
        if(dc==0) return;
        try
        {
            using var g=Graphics.FromHdc(dc);
            var c=new Canvas(g,desk.skin,desk.fonts,1,null,null,null);
            float rail=height-2*side;
            float thumb=Math.Clamp(rail*rows/Math.Max(1,count),side,rail);
            float y=side+(rail-thumb)*Math.Clamp((float)first/Math.Max(1,count-rows),0,1);
            c.Fill(R(x,0,side,height),Mix(desk.skin.Panel,desk.skin.Edge,.3));
            c.Sprite("seg32_off",R(x,0,side,side));
            c.Sprite("seg32_off",R(x,height-side,side,side));
            for(int i=0;i<4;i++)
            {
                c.Fill(R(x+side/2-i,side/2-2+i,1+2*i,1),desk.skin.Button);
                c.Fill(R(x+side/2-i,height-side/2+2-i,1+2*i,1),desk.skin.Button);
            }
            // An edit window keeps its bar also when all of it is shown.
            if(count<=rows) return;
            c.Sprite("seg32_on",R(x,y,side,thumb));
            for(int i=-1;i<=1;i++) c.Fill(R(x+side*.25f,y+thumb/2+i*2,side*.5f,1),desk.skin.Pressed);
        }
        finally { ReleaseDC(window,dc); }
    }
    private static string SizeText(long bytes) => bytes switch
    {
        >= 1L << 30 => $"{bytes / (1024d * 1024 * 1024):0.00} GiB",
        >= 1L << 20 => $"{bytes / 1048576d:0.0} MiB",
        >= 1024 => $"{bytes / 1024d:0.0} KiB",
        _ => $"{bytes} B"
    };
    private string TransferLabel() => remote.Busy ?
        $"{(remote.Total > 0 ? remote.Completed * 100 / remote.Total : 0)}%    {SizeText(remote.BytesPerSecond)}/s    {(prefs.English ? LinkMessages.English(remote.Transfer) : remote.Transfer)}" :
        T("대기 중 ", "Queued ") + remote.Pending;
    private string ExportFolder => prefs.Export != "" ? prefs.Export :
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Music", "DSi Media");
    private bool Idle => !remote.Busy && !remote.Listing && remote.Pending == 0;
    private bool FilesShown => !mini && (page is Sheet.Music or Sheet.Send or Sheet.Receive or Sheet.Convert || page == Sheet.Drawer && drawer != null && notesRead && !noteLarge);
    private RectangleF Table => Classic ? ClassicTable : R(Body.X + 14, Body.Y + 99, Body.Width - 28, Body.Height - (page == Sheet.Convert ? 246 : 207));

    private void InitFiles()
    {
        fileList.Visible = false;
        Controls.Add(fileList);
        fileList.DrawItem += PaintRow;
        fileList.SelectedIndexChanged += (_, _) => { ChosenChanged(); Invalidate(); };
        fileList.DoubleClick += (_, _) => Try(OpenSelected);
        fileList.KeyDown += (_, e) =>
        {
            if (e.KeyCode == Keys.Enter) { Try(OpenSelected); e.SuppressKeyPress = true; }
            else if (e.KeyCode == Keys.Delete) { RemoveSelected(); e.SuppressKeyPress = true; }
            else if (e.Control && e.KeyCode == Keys.A)
            {
                fileList.BeginUpdate();
                try { for (int i = 0; i < fileList.Items.Count; i++) fileList.SetSelected(i, true); }
                finally { fileList.EndUpdate(); }
                e.SuppressKeyPress = true;
            }
        };
        fileList.GotFocus += (_, _) => { focus = null; Invalidate(); };
        foreach (var control in new Control[] { this, fileList })
        {
            control.DragEnter += (_, e) => e.Effect = e.Data?.GetDataPresent(DataFormats.FileDrop) == true ?
                DragDropEffects.Copy : DragDropEffects.None;
            control.DragDrop += (_, e) => { if (e.Data?.GetData(DataFormats.FileDrop) is string[] files && !DropStamps(files)) Import(files); };
        }
        if (!Presets.Contains(prefs.Preset)) prefs.Preset = "balanced";
        RecolorList();
    }

    private void RecolorList()
    {
        fileList.BackColor = skin.Panel;
        fileList.ForeColor = skin.Ink;
        fileList.Invalidate();
    }
    private void LayoutFiles()
    {
        LayoutNote();
        LayoutSlip();
        if (!FilesShown || Table.Height < 5) return;
        if (page == Sheet.Drawer)
        {
            fileList.Bounds = Rect(In(Parts().List, 2));
            fileList.ItemHeight = Math.Clamp((int)Math.Round(zoom * 42), 16, 255);
            return;
        }
        fileList.Bounds = Rect(In(Table, 2));
        fileList.ItemHeight = Math.Max(16, (int)Math.Round(zoom * (Classic ? 20 : 31)));
    }
    // Small, skin-tinted media icons, on the same grid as the two cover sprites.
    private static void DrawMediaStamp(Canvas c, string kind, float x, float y)
    {
        var line = Mix(c.Skin.Accent, Color.FromArgb(21, 32, 53), .56);
        var paper = Mix(c.Skin.Panel, Color.White, .88);
        var mid = Mix(c.Skin.Accent, paper, .34);
        void Pixel(float u, float v, float w, float h, Color color) => c.Fill(R(x+u,y+v,w,h), color);
        switch (kind)
        {
            case "photo":
                Pixel(0,1,19,16,line);
                Pixel(1,2,17,14,paper);
                c.Grad(R(x+2,y+3,15,11), Mix(c.Skin.Accent, Color.SkyBlue, .76), Color.AliceBlue);
                Pixel(12,4,3,3,Color.Orange);
                Pixel(3,10,7,4,Color.SeaGreen);
                Pixel(4,9,5,1,Color.SeaGreen);
                Pixel(5,8,3,1,Color.SeaGreen);
                Pixel(8,12,9,2,Color.OliveDrab);
                Pixel(10,11,7,1,Color.OliveDrab);
                Pixel(12,10,4,1,Color.OliveDrab);
                break;
            case "video":
                Pixel(0,1,18,16,line);
                c.Grad(R(x+3,y+2,12,14),mid,c.Skin.Accent);
                for (int i=3; i<16; i+=4) { Pixel(1,i,1,2,paper); Pixel(16,i,1,2,paper); }
                for (int i=0; i<4; i++) Pixel(7+i,6+i,1,7-i*2,Color.White);
                break;
            case "books":
                Pixel(2,0,15,18,line);
                c.Grad(R(x+3,y+1,13,13),mid,c.Skin.Accent);
                Pixel(5,1,1,13,line);
                Pixel(8,4,6,3,paper);
                Pixel(3,15,13,2,paper);
                Pixel(11,12,2,6,Color.Tomato);
                break;
            case "music":
                c.Sprite("cover_note", R(x-1,y-1,21,21));
                break;
            default:
                Pixel(2,0,11,18,line);
                Pixel(12,4,5,14,line);
                Pixel(3,1,9,16,paper);
                Pixel(11,5,5,12,paper);
                for (int i=0; i<4; i++) Pixel(12,1+i,i+1,1,mid);
                for (int i=0; i<3; i++) Pixel(5,7+i*3,i==2 ? 6 : 9,1,line);
                break;
        }
    }

    private void PaintRow(object? sender, DrawItemEventArgs e)
    {
        if (e.Index < 0 || e.Index >= fileList.Items.Count) return;
        if (fileList.Items[e.Index] is NoteRow note) { PaintNote(e, note.Note); return; }
        if (fileList.Items[e.Index] is not Row row) return;
        var g = e.Graphics;
        var old = g.Save();
        g.TranslateTransform(e.Bounds.X, e.Bounds.Y);
        float k = zoom;
        var c = new Canvas(g, skin, fonts, k, null, null, null);
        float w = e.Bounds.Width / k, h = e.Bounds.Height / k;
        var area = R(0, 0, w, h);
        bool selected = (e.State & DrawItemState.Selected) != 0;
        if (Classic)
        {
            c.Fill(area, selected ? Skin.Hex("3975ca") : e.Index % 2 == 0 ? Color.White : Skin.Hex("edf3fb"));
            var text = selected ? Color.White : skin.Ink;
            bool playingRow = currentSong == row.Path;
            c.Mid(playingRow ? "▶" : (e.Index + 1).ToString(), R(2,0,40,h), text, 11);
            c.Mid("♪", R(43,0,22,h), selected ? text : skin.Accent, 13, true);
            DrawTrack(c,row,w,h,text,text,playingRow);
            c.Right(row.Size,R(w-92,0,82,h),text,11.5f);
            if (fileList.Focused && (e.State & DrawItemState.Focus) != 0) c.Frame(In(area,1),A(text,92));
            g.Restore(old);
            return;
        }
        if(skin.Id=="luna") c.Fill(area,selected?Skin.Hex("316ac5"):Color.White);
        else if(skin.Id=="classicamp") c.Fill(area,selected?Skin.Hex("9ac7f2"):Color.Black);
        else if(selected && skin.Id is ("diner" or "ipod" or "itunes")) c.Grad(area,Mix(skin.Accent,Color.White,.18),skin.Accent);
        else if (selected) c.Sprite("row_sel20", area);
        else c.Fill(area, e.Index % 2 == 0 ? skin.Panel : Mix(skin.Panel, skin.Background, .38));
        bool folder = row.Entry?.Directory == true;
        bool now = row.Path == currentSong && page == Sheet.Music;
        Color ink = selected ? skin.Select : now ? skin.Accent : skin.Ink;
        Color sub = selected ? skin.Select : skin.Subtle;
        c.Mid(now ? "▶" : (e.Index + 1).ToString("00"), R(2, 0, 40, h), sub, 11, true, "Tahoma");
        if(Luna.For(skin) is {} xp && (folder || page==Sheet.Music || TransferPaths.Playable(row.Path)))
            xp.Icon(c,folder?2:0,R(44,(h-18)/2,18,18));
        else if (folder || page == Sheet.Music || TransferPaths.Playable(row.Path))
            c.Sprite(folder ? "cover_folder" : "cover_note", R(43, (h - 21) / 2, 21, 21));
        else
            DrawMediaStamp(c, TransferPaths.Classify(row.Path), 44, MathF.Round((h - 18) / 2));
        if (LibraryLayout && page == Sheet.Music)
            DrawTrack(c, row, w, h, ink, sub, now);
        else
        {
            c.Text(row.Label, R(71, 0, w - 261, h), ink, 13, now || folder);
            c.Text(row.Detail, R(w - 180, 0, 88, h), sub, 12);
        }
        c.Right(row.Size, R(w - 92, 0, 82, h), sub, 12, false, "Tahoma");
        if (fileList.Focused && (e.State & DrawItemState.Focus) != 0) c.Frame(In(area, 1), A(ink, 112));
        g.Restore(old);
    }
    private Row[] Selected() => fileList.SelectedItems.OfType<Row>().ToArray();
    // The list last filled: its scroll position belongs to that page and folder only.
    private (Sheet Page, string Folder)? shown;
    private string SizeLabel(long bytes) => bytes >= 0 ? SizeText(bytes) : "—";
    private void ShowFiles()
    {
        if (page == Sheet.Drawer) { FilterNotes(); return; }
        if (!FilesShown) { fileList.Visible = false; return; }
        var old = Selected().Select(r => r.Path).ToHashSet(StringComparer.OrdinalIgnoreCase);
        var list = (page, page == Sheet.Receive ? remote.Folder : "");
        int top = shown == list ? fileList.TopIndex : 0;
        shown = list;
        fileList.BeginUpdate();
        try
        {
            fileList.Items.Clear();
            if (page == Sheet.Receive)
            {
                foreach (var e in remote.Entries)
                    fileList.Items.Add(new Row(TransferPaths.Join(remote.Folder, e.Name), e.Name,
                        e.Directory ? T("폴더", "Folder") : Extension(e.Name), e.Directory ? "" : SizeText(e.Size), e));
            }
            else
            {
                IReadOnlyList<string> files = page == Sheet.Music ? VisibleMusic : page == Sheet.Send ? send : convert;
                // Photo pairs decide the destination on the Send page only.
                var photos = page == Sheet.Send ? TransferPaths.PhotoStems(files).ToHashSet(StringComparer.OrdinalIgnoreCase) :
                    new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                if (page == Sheet.Send)
                    foreach (var item in photoResults) photos.Add(Path.ChangeExtension(item, null)!);
                var rows = new object[files.Count];
                for (int i = 0; i < rows.Length; i++)
                {
                    var file = files[i];
                    string size;
                    if (sizes.TryGetValue(file, out long known)) size = SizeLabel(known);
                    // A library may hold thousands of songs on a slow or absent drive:
                    // the tag worker reads their sizes and FillSizes shows them.
                    else if (page == Sheet.Music) size = "";
                    else
                        try { size = SizeText(new FileInfo(file).Length); }
                        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { size = "—"; }
                    var detail = page == Sheet.Send ? destination == "auto" ? TransferPaths.Destination(file, photos) : destination : Extension(file);
                    rows[i] = new Row(file, Path.GetFileName(file), detail, size);
                }
                fileList.Items.AddRange(rows);
            }
            fileList.Visible = fileList.Items.Count > 0;
            for (int i = 0; i < fileList.Items.Count; i++)
                if (fileList.Items[i] is Row row && old.Contains(row.Path)) fileList.SetSelected(i, true);
            RecolorList();
            LayoutFiles();
            // A refresh (sort, search results, tags) keeps the scroll position.
            if (top > 0 && top < fileList.Items.Count) fileList.TopIndex = top;
        }
        finally { fileList.EndUpdate(); }
        Invalidate();
    }
    private static string Extension(string path) => Path.GetExtension(path).TrimStart('.').ToUpperInvariant();

    // Sizes that the worker has read since the rows were made. The row text
    // stays the same, so the list keeps its selection and scroll position.
    private void FillSizes()
    {
        if (page != Sheet.Music || !FilesShown) return;
        for (int i = 0; i < fileList.Items.Count; i++)
            if (fileList.Items[i] is Row { Size: "" } row && sizes.TryGetValue(row.Path, out long known))
                fileList.Items[i] = row with { Size = SizeLabel(known) };
    }

    private void OpenSelected()
    {
        if (page == Sheet.Drawer) { OpenPicked(); return; }
        var selected = Selected();
        if (selected.Length == 0) return;
        var first = selected[0];
        switch (page)
        {
            case Sheet.Music: PlayLocal(first.Path); break;
            case Sheet.Receive:
                if (!Idle) return;
                if (first.Entry?.Directory == true) link.Browse(first.Path);
                else if (TransferPaths.Playable(first.Path)) OnDevice(true);
                else Receive();
                break;
            case Sheet.Send:
            case Sheet.Convert: Notify(first.Path); break;
        }
    }
    private void RemoveSelected()
    {
        // Only the button of the page moves a note away.
        if (page == Sheet.Drawer) return;
        if (page == Sheet.Receive || (page == Sheet.Convert && converting != null)) return;
        var items = page == Sheet.Music ? music : page == Sheet.Send ? send : convert;
        var chosen = Selected();
        // Only the list entries go; the files themselves stay where they are.
        // One pass: removing 5000 selected songs one by one takes quadratic time.
        var gone = chosen.Select(r => r.Path).ToHashSet(StringComparer.Ordinal);
        items.RemoveAll(gone.Contains);
        foreach (var row in chosen)
        {
            if (page == Sheet.Music && row.Path == currentSong)
            {
                var old = player;
                currentSong = null;
                ClearCover();
                player = null;
                old?.Close();
                playing = loading = false;
            }
        }
        if (page == Sheet.Music) LibraryChanged();
        ShowFiles();
    }
    private void AddMusic()
    {
        if (page != Sheet.Music || mini) Go(Sheet.Music);
        PickFiles();
    }
    private void PickFiles()
    {
        if (page is not (Sheet.Send or Sheet.Convert)) Go(Sheet.Music);
        using var dialog = new OpenFileDialog
        {
            Multiselect = true,
            CheckFileExists = true,
            Filter = page == Sheet.Music ? "MP3, FLAC|*.mp3;*.flac" : T("모든 파일|*.*", "All files|*.*")
        };
        if (dialog.ShowDialog(this) == DialogResult.OK) Import(dialog.FileNames, page);
    }

    public void Import(string[] files, Sheet? wanted = null) => Try(() =>
    {
        // A dropped folder adds the MP3 and FLAC files below it. It is read
        // on a worker: a large or slow folder must not freeze the window.
        if (files.Any(Directory.Exists)) { _ = ImportScanned(files, wanted); return; }
        AddFiles(files.Where(File.Exists).Select(Path.GetFullPath).ToArray(), wanted);
    });

    // Full paths that exist, or were just listed by a scan: no file access here.
    private void AddFiles(string[] paths, Sheet? wanted)
    {
        paths = paths.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        if (paths.Length == 0) { Notify(T("MP3·FLAC 또는 보낼 파일을 선택하세요.", "Choose MP3, FLAC or files to send.")); return; }
        Sheet target = wanted ?? (page is Sheet.Convert or Sheet.Send ? page : paths.All(TransferPaths.Audio) ? Sheet.Music : Sheet.Send);
        if (target == Sheet.Convert && converting != null) throw new IOException(T("변환이 진행 중입니다.", "Conversion is running."));
        var list = target == Sheet.Music ? music : target == Sheet.Convert ? convert : send;
        if (target == Sheet.Music) paths = paths.Where(TransferPaths.Audio).ToArray();
        var additions = paths.Except(list, StringComparer.OrdinalIgnoreCase).ToArray();
        int limit = target == Sheet.Music ? MusicLimit : 512;
        if (additions.Length + list.Count > limit)
            throw new IOException(T($"목록은 최대 {limit}개까지 넣을 수 있습니다.", $"A list holds up to {limit} items."));
        list.AddRange(additions);
        if (target == Sheet.Music && additions.Length > 0) LibraryChanged();
        if (target == Sheet.Music && !USB) source = Source.Local;
        if (page != target || mini) Go(target); else ShowFiles();
        if (additions.Length > 0)
        {
            fileList.ClearSelected();
            SelectPath(additions[0]);
        }
        Notify(T($"목록에 {additions.Length}개 추가  ·  전체 {list.Count}개", $"Added {additions.Length}  ·  {list.Count} files"));
    }
    // Select a row by path; the music page may be filtered.
    private void SelectPath(string path)
    {
        for (int i = 0; i < fileList.Items.Count; i++)
            if (fileList.Items[i] is Row row && string.Equals(row.Path, path, StringComparison.OrdinalIgnoreCase))
            { fileList.SelectedIndex = i; return; }
    }
    private void Send() => SendFiles(send.ToArray());
    private void SendFiles(string[] paths)
    {
        if (!remote.Connected) { DevicePage(false); return; }
        if (Idle && paths.Length > 0) link.Send(paths, destination, paths.Where(photoResults.Contains).ToArray());
    }
    private void QueueForSend(IEnumerable<string> paths, string to = "auto")
    {
        destination = to;
        Import(paths.ToArray(), Sheet.Send);
    }
    private void BrowseParent()
    {
        string current = remote.Folder;
        int end = current.LastIndexOf('/');
        link.Browse(end < 0 ? "" : current[..end]);
    }
    private void OnDevice(bool now)
    {
        var items = Selected().Where(r => r.Entry is { Directory: false } && TransferPaths.Playable(r.Path)).Select(r => r.Entry!).ToArray();
        if (items.Length == 0 || !Idle) return;
        link.Tracks(now ? [items[0]] : items, now);
        if (now) ChangeSource(Source.Wifi);
    }
    private void Receive()
    {
        var items = Selected().Where(r => r.Entry is { Directory: false }).Select(r => r.Entry!).ToArray();
        if (Idle && items.Length > 0) link.Receive(items);
    }
    private void PickFolder(bool export)
    {
        string path = export ? ExportFolder : remote.Inbox;
        using var dialog = new FolderBrowserDialog
        {
            InitialDirectory = Directory.Exists(path) ? path : "",
            UseDescriptionForTitle = true,
            Description = T("결과 파일 저장 폴더", "Destination folder")
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        if (export) prefs.Export = dialog.SelectedPath;
        else { link.SetInbox(dialog.SelectedPath); prefs.Inbox = dialog.SelectedPath; }
        Remember();
    }
    private static void OpenFolder(string path)
    {
        Directory.CreateDirectory(path);
        if (Directory.Exists(path)) Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });
    }
}
