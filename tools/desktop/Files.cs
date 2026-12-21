using System.Diagnostics;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private readonly ListBox fileList = new TrackList();
    private readonly List<string> send = [], convert = [], converted = [];
    private readonly record struct Row(string Path, string Label, string Detail, string Size, RemoteEntry? Entry = null);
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
            AccessibleName = "DSi Music";
            AllowDrop = true;
            SetStyle(ControlStyles.OptimizedDoubleBuffer, true);
        }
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
    private bool FilesShown => !mini && page is Sheet.Music or Sheet.Send or Sheet.Receive or Sheet.Convert;
    private RectangleF Table => R(Body.X + 14, Body.Y + 99, Body.Width - 28, Body.Height - (page == Sheet.Convert ? 246 : 207));

    private void InitFiles()
    {
        fileList.Visible = false;
        Controls.Add(fileList);
        fileList.DrawItem += PaintRow;
        fileList.SelectedIndexChanged += (_, _) => Invalidate();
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
            control.DragDrop += (_, e) => { if (e.Data?.GetData(DataFormats.FileDrop) is string[] files) Import(files); };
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
        if (!FilesShown || Table.Height < 5) return;
        fileList.Bounds = Rect(In(Table, 2));
        fileList.ItemHeight = Math.Max(21, (int)Math.Round(zoom * 31));
    }
    private void PaintRow(object? sender, DrawItemEventArgs e)
    {
        if (e.Index < 0 || e.Index >= fileList.Items.Count || fileList.Items[e.Index] is not Row row) return;
        var g = e.Graphics;
        var old = g.Save();
        g.TranslateTransform(e.Bounds.X, e.Bounds.Y);
        float k = zoom;
        var c = new Canvas(g, skin, fonts, k, null, null, null);
        float w = e.Bounds.Width / k, h = e.Bounds.Height / k;
        var area = R(0, 0, w, h);
        bool selected = (e.State & DrawItemState.Selected) != 0;
        if (selected) c.Sprite("row_sel20", area);
        else c.Fill(area, e.Index % 2 == 0 ? skin.Panel : Mix(skin.Panel, skin.Background, .38));
        bool folder = row.Entry?.Directory == true;
        bool now = row.Path == currentSong && page == Sheet.Music;
        Color ink = selected ? skin.Select : now ? skin.Accent : skin.Ink;
        Color sub = selected ? skin.Select : skin.Subtle;
        c.Mid(now ? "▶" : (e.Index + 1).ToString("00"), R(2, 0, 40, h), sub, 11, true, "Tahoma");
        if (folder || TransferPaths.Audio(row.Path))
            c.Sprite(folder ? "cover_folder" : "cover_note", R(43, (h - 21) / 2, 21, 21));
        else
        {
            c.Fill(R(46, 6, 15, 19), Mix(skin.Accent, skin.Panel, .85));
            c.Frame(R(46, 6, 15, 19), skin.Edge);
            for (int i = 0; i < 3; i++) c.Line(49, 11 + i * 4, 57, 11 + i * 4, skin.Accent);
        }
        c.Text(row.Label, R(71, 0, w - 261, h), ink, 13, now || folder);
        c.Text(row.Detail, R(w - 180, 0, 88, h), sub, 12);
        c.Right(row.Size, R(w - 92, 0, 82, h), sub, 12, false, "Tahoma");
        if (fileList.Focused && (e.State & DrawItemState.Focus) != 0) c.Frame(In(area, 1), A(ink, 112));
        g.Restore(old);
    }
    private Row[] Selected() => fileList.SelectedItems.OfType<Row>().ToArray();
    private void ShowFiles()
    {
        if (!FilesShown) { fileList.Visible = false; return; }
        var old = Selected().Select(r => r.Path).ToHashSet(StringComparer.OrdinalIgnoreCase);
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
                var files = page == Sheet.Music ? music : page == Sheet.Send ? send : convert;
                var photos = TransferPaths.PhotoStems(files).ToHashSet(StringComparer.OrdinalIgnoreCase);
                if (page == Sheet.Send)
                    foreach (var item in photoResults) photos.Add(Path.ChangeExtension(item, null)!);
                foreach (var file in files)
                {
                    string size;
                    try { size = SizeText(new FileInfo(file).Length); }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException) { size = "—"; }
                    var detail = page == Sheet.Send ? destination == "auto" ? TransferPaths.Destination(file, photos) : destination : Extension(file);
                    fileList.Items.Add(new Row(file, Path.GetFileName(file), detail, size));
                }
            }
            fileList.Visible = fileList.Items.Count > 0;
            for (int i = 0; i < fileList.Items.Count; i++)
                if (fileList.Items[i] is Row row && old.Contains(row.Path)) fileList.SetSelected(i, true);
            RecolorList();
            LayoutFiles();
        }
        finally { fileList.EndUpdate(); }
        Invalidate();
    }
    private static string Extension(string path) => Path.GetExtension(path).TrimStart('.').ToUpperInvariant();

    private void OpenSelected()
    {
        var selected = Selected();
        if (selected.Length == 0) return;
        var first = selected[0];
        switch (page)
        {
            case Sheet.Music: PlayLocal(first.Path); break;
            case Sheet.Receive:
                if (!Idle) return;
                if (first.Entry?.Directory == true) link.Browse(first.Path);
                else if (TransferPaths.Audio(first.Path)) OnDevice(true);
                else Receive();
                break;
            case Sheet.Send:
            case Sheet.Convert: Notify(first.Path); break;
        }
    }
    private void RemoveSelected()
    {
        if (page == Sheet.Receive || (page == Sheet.Convert && converting != null)) return;
        var items = page == Sheet.Music ? music : page == Sheet.Send ? send : convert;
        foreach (var row in Selected())
        {
            items.Remove(row.Path);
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
        var paths = files.Where(File.Exists).Select(Path.GetFullPath).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        if (paths.Length == 0) { Notify(T("폴더 대신 파일을 선택하세요.", "Drop individual files.")); return; }
        Sheet target = wanted ?? (page is Sheet.Convert or Sheet.Send ? page : paths.All(TransferPaths.Audio) ? Sheet.Music : Sheet.Send);
        if (target == Sheet.Convert && converting != null) throw new IOException(T("변환이 진행 중입니다.", "Conversion is running."));
        var list = target == Sheet.Music ? music : target == Sheet.Convert ? convert : send;
        if (target == Sheet.Music) paths = paths.Where(TransferPaths.Audio).ToArray();
        var additions = paths.Except(list, StringComparer.OrdinalIgnoreCase).ToArray();
        if (additions.Length + list.Count > 512) throw new IOException(T("목록은 최대 512개까지 넣을 수 있습니다.", "A list holds up to 512 items."));
        list.AddRange(additions);
        if (target == Sheet.Music && !USB) source = Source.Local;
        if (page != target || mini) Go(target); else ShowFiles();
        if (additions.Length > 0)
        {
            fileList.ClearSelected();
            fileList.SelectedIndex = list.Count - additions.Length;
        }
        Notify(T($"목록에 {additions.Length}개 추가  ·  전체 {list.Count}개", $"Added {additions.Length}  ·  {list.Count} files"));
    });
    private void Send() => SendFiles(send.ToArray());
    private void SendFiles(string[] paths)
    {
        if (!remote.Connected) { DevicePage(false); return; }
        if (Idle && paths.Length > 0) link.Send(paths, destination, paths.Where(photoResults.Contains).ToArray());
    }
    private void QueueForSend(IEnumerable<string> paths)
    {
        destination = "auto";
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
        var items = Selected().Where(r => r.Entry is { Directory: false } && TransferPaths.Audio(r.Path)).Select(r => r.Entry!).ToArray();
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
