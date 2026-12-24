using System.Drawing.Imaging;
using System.Globalization;
using System.Text;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

// The songs of a month: the five heard most, with the notes and drawings of
// that month on one page of the diary. The page can be saved as a picture.
internal sealed class MonthSheet : IDisposable
{
    internal const int Width = 760, Height = 1000, Songs = 5, Pictures = 6, Texts = 3;
    public required int Year, Month;
    public List<(HeardMonth.Top Top, string? Pc, Bitmap? Cover)> Top { get; } = [];
    public List<(Note Note, Bitmap Picture)> Drawn { get; } = [];
    public List<(Note Note, string Text)> Written { get; } = [];
    public int Heard, Notes;        // songs and notes of the whole month

    private static readonly Color paper = Color.FromArgb(255, 251, 236), rule = Color.FromArgb(234, 160, 146), ink = Color.FromArgb(46, 40, 46),
        edge = Color.FromArgb(150, 104, 84), faint = Color.FromArgb(150, 138, 128);

    public void Dispose()
    {
        foreach (var t in Top) t.Cover?.Dispose();
        foreach (var d in Drawn) d.Picture.Dispose();
    }

    /// <summary>Reads everything the page shows. Runs on a worker.</summary>
    internal static MonthSheet Read(HeardMonth month, DrawerStore? drawer, Func<HeardMonth.Row, string?> onPc, CancellationToken stop)
    {
        var m = new MonthSheet { Year = month.Year, Month = month.Month, Heard = month.Most(int.MaxValue).Count };
        foreach (var t in month.Most(Songs))
        {
            stop.ThrowIfCancellationRequested();
            string? file = onPc(t.Song);
            Bitmap? cover = null;
            if (file != null)
                try
                {
                    string a = "", b = "", d = "";
                    cover = AlbumCover.Load(file, FileTags.Read(file, ref a, ref b, ref d), stop);
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or OutOfMemoryException) { }
            m.Top.Add((t, file, cover));
        }
        if (drawer == null || !Directory.Exists(drawer.Root)) return m;
        List<Note> all;
        try { all = drawer.List(out _, stop); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return m; }
        var mine = all.Where(n => !n.Trashed && !n.Making && n.When is { } d && d.Year == month.Year && d.Month == month.Month && !DrawerStore.Apart(n.Folder)).OrderByDescending(n => n.Date).ToList();
        m.Notes = mine.Count;
        // Those that belong to one of the five first.
        bool Tied(Note n) => m.Top.Any(t => n.Song.Length > 0 && string.Equals(n.Song, t.Top.Song.Path, StringComparison.OrdinalIgnoreCase) || n.Title.Length > 0 && string.Equals(n.Title, t.Top.Song.Title, StringComparison.OrdinalIgnoreCase));
        foreach (var n in mine.OrderByDescending(Tied))
        {
            stop.ThrowIfCancellationRequested();
            try
            {
                string path = drawer.Full(n.File);
                if (Path.GetExtension(n.Name).ToLowerInvariant() is ".png" or ".gif" or ".jpg" or ".jpeg")
                {
                    if (m.Drawn.Count >= Pictures || new FileInfo(path).Length > NotePicture.Limit) continue;
                    if (NotePicture.Load(File.ReadAllBytes(path)) is { } b) m.Drawn.Add((n, b));
                }
                else if (n.Kind is NoteKind.Memo or NoteKind.Sticky && m.Written.Count < Texts && new FileInfo(path).Length <= DrawerStore.TextLimit &&
                    Encoding.UTF8.GetString(File.ReadAllBytes(path)).Trim() is { Length: > 0 } text) m.Written.Add((n, text));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
        m.Drawn.Sort((a, b) => a.Note.Date.CompareTo(b.Note.Date));
        m.Written.Sort((a, b) => a.Note.Date.CompareTo(b.Note.Date));
        return m;
    }

    internal string Title(bool english) => english ? new DateTime(Year, Month, 1).ToString("MMMM yyyy", CultureInfo.InvariantCulture) : $"{Year}년 {Month}월";

    /// <summary>The page. Its own paper and ink, so that it looks the same with every skin.</summary>
    internal Bitmap Draw(Skin skin, Typefaces fonts, bool english)
    {
        var page = new Bitmap(Width, Height);
        using var g = Graphics.FromImage(page);
        var c = new Canvas(g, skin, fonts, 1, null, null, null);
        string T(string ko, string en) => english ? en : ko;
        c.Fill(R(0, 0, Width, Height), edge);
        c.Fill(R(6, 6, Width - 12, Height - 12), paper);
        for (int y = 118; y < Height - 24; y += 30) c.Fill(R(6, y, Width - 12, 1), Mix(paper, Color.FromArgb(150, 180, 200), .34));
        c.Fill(R(52, 6, 1, Height - 12), rule);
        c.Text(Title(english), R(70, 28, 420, 44), ink, 30, true);
        c.Text(T("이달의 노래", "Songs of the month"), R(70, 72, 420, 30), edge, 18, true);
        c.Right(T($"들은 노래 {Heard}곡  ·  적은 것 {Notes}개", $"{Heard} songs heard  ·  {Notes} notes"), R(400, 76, Width - 434, 24), faint, 14);
        c.Fill(R(70, 108, Width - 104, 2), rule);

        float at = 122;
        int most = Top.Count > 0 ? (int)Top[0].Top.Count : 1, days = DateTime.DaysInMonth(Year, Month);
        for (int i = 0; i < Top.Count; i++, at += 82)
        {
            var (t, _, cover) = Top[i];
            c.Mid((i + 1).ToString(CultureInfo.InvariantCulture), R(8, at + 14, 42, 36), edge, 26, true, "Tahoma");
            var box = R(70, at, 64, 64);
            c.Fill(R(box.X + 2, box.Y + 2, 64, 64), A(Color.Black, 40));
            if (cover != null)
            {
                float side = Math.Min(cover.Width, cover.Height);
                c.Image(cover, box, R((cover.Width - side) / 2, (cover.Height - side) / 2, side, side));
            }
            else
            {
                c.Fill(box, Mix(paper, rule, .35));
                c.Mid("♪", box, edge, 30);
            }
            c.Frame(box, edge);
            string title = t.Song.Title.Length > 0 ? t.Song.Title : Path.GetFileNameWithoutExtension(t.Song.Path);
            c.Text(title, R(148, at - 2, Width - 148 - 120, 28), ink, 19, true);
            c.Text(t.Song.Artist, R(148, at + 25, Width - 148 - 120, 20), faint, 14);
            c.Right(T($"{t.Count}번", t.Count == 1 ? "once" : $"{t.Count} times"), R(Width - 150, at + 2, 116, 26), edge, 18, true);
            // The days it was heard on, as in a calendar strip.
            float cell = (Width - 148 - 34) / (float)days;
            for (int d = 0; d < days; d++)
            {
                var day = R(148 + d * cell, at + 50, cell - 3, 12);
                if ((t.Days >> d & 1) != 0) c.Fill(day, Mix(rule, edge, most > 0 ? .55 * t.Count / most : 0));
                else c.Frame(day, Mix(paper, edge, .28));
            }
        }
        if (Top.Count == 0) c.Text(T("아직 들은 기록이 없어요", "Nothing heard yet"), R(70, 130, 500, 30), faint, 17);

        // Pictures side by side in rows, whole dots only.
        at = Math.Max(at + 6, 250);
        c.Fill(R(70, at, Width - 104, 1), rule);
        at += 14;
        float left = 70, room = Width - 34 - 70, bottom = Height - 28;
        if (Drawn.Count > 0)
        {
            float words = Written.Count > 0 ? 118 : 0;
            int across = Drawn.Count <= 2 ? Drawn.Count : 3, down = (Drawn.Count + across - 1) / across;
            float cw = (room - (across - 1) * 14) / across, ch = Math.Min(cw * .78f, (bottom - words - at - (down - 1) * 24) / down - 20);
            for (int i = 0; i < Drawn.Count; i++)
            {
                var (note, b) = Drawn[i];
                var cell = R(left + i % across * (cw + 14), at + i / across * (ch + 26), cw, ch);
                float fit = Math.Min(cw / b.Width, ch / b.Height), whole = fit >= 1 ? MathF.Floor(fit) : fit;
                var place = R(MathF.Round(cell.X + (cw - b.Width * whole) / 2), MathF.Round(cell.Y + (ch - b.Height * whole) / 2), MathF.Round(b.Width * whole), MathF.Round(b.Height * whole));
                c.Fill(R(place.X + 3, place.Y + 3, place.Width, place.Height), A(Color.Black, 44));
                c.Fill(place, Color.White);
                c.Image(b, place, pixel: whole >= 1);
                c.Frame(In(place, -.5f), edge);
                c.Mid(Day(note, english), R(cell.X, cell.Bottom + 2, cw, 18), faint, 12);
            }
            at += down * (ch + 26) + 4;
        }
        if (Written.Count > 0 && bottom - at > 60)
        {
            float cw = (room - (Written.Count - 1) * 14) / Written.Count, high = Math.Min(150, bottom - at);
            for (int i = 0; i < Written.Count; i++)
            {
                var (note, text) = Written[i];
                var card = R(left + i * (cw + 14), at, cw, high);
                c.Fill(R(card.X + 3, card.Y + 3, cw, high), A(Color.Black, 44));
                c.Fill(card, Color.FromArgb(255, 238, 150));
                c.Frame(card, Mix(edge, Color.FromArgb(255, 238, 150), .4));
                float line = card.Y + 8;
                foreach (string paragraph in text.Replace("\r", "").Split('\n'))
                {
                    string rest = paragraph;
                    do
                    {
                        if (line + 19 > card.Bottom - 22) { rest = ""; break; }
                        int n = Math.Max(1, fonts.Fit(rest, 14, false, cw - 20));
                        n = rest.Length == 0 ? 0 : n;
                        c.Text(rest[..n], R(card.X + 10, line, cw - 14, 19), ink, 14);
                        line += 19;
                        rest = rest[n..];
                    } while (rest.Length > 0);
                }
                c.Right(Day(note, english), R(card.X, card.Bottom - 21, cw - 8, 18), faint, 12);
            }
        }
        return page;
    }
    private static string Day(Note n, bool english) => n.When is { } d ? english ? d.ToString("MMM d", CultureInfo.InvariantCulture) : $"{d.Month}월 {d.Day}일" : "";

    /// <summary>A mixtape of the songs that are on the card, as tape_list.h reads it.</summary>
    internal byte[]? Tape(bool english)
    {
        var songs = Top.Where(t => t.Top.Song.Path.Length > 0).Select(t => t.Top.Song).ToArray();
        if (songs.Length == 0) return null;
        var text = new StringBuilder("#EXTM3U\n#PLAYLIST:").Append(english ? "Songs of " + Title(true) : Title(false) + "의 노래").Append('\n');
        text.Append(CultureInfo.InvariantCulture, $"#DSI-TAPE:kind=C60,side=A,color={Month % 4},date={Year}-{Month:00}\n");
        uint used = 0;
        bool turned = false;
        foreach (var s in songs)
        {
            if (!turned && used > 0 && used + s.Length > 1800) { text.Append("#DSI-SIDE:B\n"); turned = true; }
            used += s.Length;
            text.Append(CultureInfo.InvariantCulture, $"#EXTINF:{(s.Length > 0 ? s.Length : -1)},{CardText.Clean(s.Title, 95)}\n");
            if (s.Artist.Length > 0) text.Append("#EXTART:").Append(CardText.Clean(s.Artist, 95)).Append('\n');
            text.Append("../../").Append(s.Path).Append('\n');
        }
        return Encoding.UTF8.GetBytes(text.ToString());
    }
}

internal sealed partial class StudioForm
{
    private int monthYear, monthNumber;
    private MonthSheet? monthSheet;
    private Bitmap? monthPicture;
    private CancellationTokenSource? monthReading;
    private Skin? monthSkin;
    private bool monthEnglish;

    private string MonthText()
    {
        if (SyncFolder is not { } folder) return "—";
        var last = HeardMonth.Months(folder).DefaultIfEmpty().Max();
        return last.Item1 == 0 ? T("합친 기록 없음", "Nothing merged yet") : T($"{last.Item1}년 {last.Item2}월까지", $"Up to {last.Item1}-{last.Item2:00}");
    }
    private void OpenMonth()
    {
        if (monthYear == 0) (monthYear, monthNumber) = (DateTime.Now.Year, DateTime.Now.Month);
        syncMonth = true;
        MonthRead();
    }
    private void MonthTurn(int by)
    {
        if (by == 0) return;
        var d = new DateTime(monthYear, monthNumber, 1).AddMonths(by);
        if (d.Year is < 2000 or > 2099 || d > DateTime.Now) return;
        (monthYear, monthNumber) = (d.Year, d.Month);
        MonthRead();
    }
    internal void ShowMonth(int year, int month) { (monthYear, monthNumber) = (year, month); OpenMonth(); }

    // The copy of the months here, and what was heard on this PC since.
    private void MonthRead()
    {
        if (!syncMonth || SyncFolder is not { } folder) return;
        monthReading?.Cancel();
        var stop = monthReading = new CancellationTokenSource();
        var token = stop.Token;
        var (year, month) = (monthYear, monthNumber);
        var here = music.ToArray();
        syncTags = [.. tags];
        var names = syncTags;
        string copy = syncChoice.Drawer.Length > 0 ? syncChoice.Drawer : drawer?.Root ?? "";
        string? root = syncWifi ? null : syncRoot;
        Task.Run(() =>
        {
            MonthSheet? sheet = null;
            try
            {
                var m = HeardMonth.Load(folder, year, month) ?? new HeardMonth(year, month);
                // Any card this PC knows: its book has the places of the songs.
                var books = Directory.Exists(folder) ? Directory.EnumerateFiles(folder, "card-*.json").Select(f => uint.TryParse(Path.GetFileNameWithoutExtension(f).AsSpan(5), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint id) ? SyncBook.Load(folder, id) : null).OfType<SyncBook>().ToArray() : [];
                var switched = HeardSwitch.Load(folder);
                if (switched.Me != 0) m.Merge(SyncHeard.FromPc(SongsFolder, year, month, switched.Me, books.Length > 0 ? OnCardBy(books[0]) : (_, _, _) => null));
                else m.Merge(SyncHeard.FromPc(SongsFolder, year, month, 1, (_, _, _) => null));
                var byName = new Dictionary<(string, string), string>();
                foreach (var (file, t) in names) byName.TryAdd((t.Title.ToLowerInvariant(), t.Artist.ToLowerInvariant()), file);
                string? OnPc(HeardMonth.Row s)
                {
                    foreach (var b in books) if (SyncMusic.OnPc(b, s.Path) is { } known) return known;
                    if (byName.TryGetValue((s.Title.ToLowerInvariant(), s.Artist.ToLowerInvariant()), out var file) && File.Exists(file)) return file;
                    if (root == null || s.Path.Length == 0) return null;
                    string there = Path.Combine(root, s.Path.Replace('/', Path.DirectorySeparatorChar));
                    return File.Exists(there) ? there : null;
                }
                sheet = MonthSheet.Read(m, copy.Length > 0 ? new DrawerStore(copy) : null, OnPc, token);
            }
            catch (OperationCanceledException) { return; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { OnUi(() => Notify(SyncError(e), 9000)); }
            if (!OnUi(() =>
            {
                if (stop != monthReading) { sheet?.Dispose(); return; }
                monthReading = null;
                monthSheet?.Dispose();
                monthSheet = sheet;
                monthPicture?.Dispose();
                monthPicture = null;
                SyncPaint();
            })) sheet?.Dispose();
        }, CancellationToken.None);
        SyncPaint();
    }
    private Bitmap? MonthPicture()
    {
        if (monthSheet == null) return null;
        if (monthPicture != null && monthSkin == skin && monthEnglish == prefs.English) return monthPicture;
        monthPicture?.Dispose();
        (monthSkin, monthEnglish) = (skin, prefs.English);
        return monthPicture = monthSheet.Draw(skin, fonts, prefs.English);
    }

    private void SaveMonth()
    {
        if (monthSheet == null) return;
        using var dialog = new SaveFileDialog { DefaultExt = "png", AddExtension = true, Filter = T("PNG 그림|*.png", "PNG picture|*.png"), FileName = T("이달의 노래 ", "Songs of ") + $"{monthYear}-{monthNumber:00}.png", OverwritePrompt = true };
        if (dialog.ShowDialog(this) == DialogResult.OK) Try(() => SaveMonth(dialog.FileName));
    }
    internal void SaveMonth(string file)
    {
        if (MonthPicture() is not { } picture) return;
        string fresh = file + ".tmp";
        using (var output = new FileStream(fresh, FileMode.Create, FileAccess.Write)) picture.Save(output, ImageFormat.Png);
        File.Move(fresh, file, true);
        Notify(T("그림으로 저장했어요  ·  ", "Saved  ·  ") + file);
    }
    internal void TapeMonth()
    {
        if (monthSheet?.Tape(prefs.English) is not { } tape) return;
        string name = "Drawer/Mixtapes/" + T($"{monthYear}년 {monthNumber}월의 노래", $"Songs of {monthYear}-{monthNumber:00}") + ".m3u8";
        _ = WorkSync(T("믹스테이프를 만드는 중", "Making a mixtape"), (card, _, _) =>
        {
            card.Put(tape, name, true, true);
            return () => Notify(T("서랍에 믹스테이프를 넣었어요  ·  ", "Mixtape in the drawer  ·  ") + name);
        });
    }

    private void DrawMonth(Canvas c, RectangleF at, bool ready)
    {
        var s = skin;
        float keys = Math.Clamp(at.Width * .27f, 132, 168), x = at.Right - keys;
        var box = R(at.X, at.Y, at.Width - keys - 14, at.Height);
        c.Fill(box, Mix(s.Panel, s.Background, .5));
        if (MonthPicture() is { } picture)
        {
            float k = Math.Min((box.Width - 12) / picture.Width, (box.Height - 12) / picture.Height);
            var place = R(box.X + (box.Width - picture.Width * k) / 2, box.Y + (box.Height - picture.Height * k) / 2, picture.Width * k, picture.Height * k);
            c.Fill(R(place.X + 3, place.Y + 3, place.Width, place.Height), A(Color.Black, 70));
            c.Image(picture, place);
        }
        else c.Mid(monthReading != null ? T("읽는 중…", "Reading…") : "—", box, s.Subtle, 13);
        c.Frame(box, s.Edge);

        var now = new DateTime(monthYear, monthNumber, 1);
        c.Key("month.back", "◀", R(x, at.Y, 32, 28), () => MonthTurn(-1), false, monthYear > 2000);
        c.Key("month.next", "▶", R(at.Right - 32, at.Y, 32, 28), () => MonthTurn(1), false, now.AddMonths(1) <= DateTime.Now);
        c.Mid(prefs.English ? now.ToString("MMM yyyy", CultureInfo.InvariantCulture) : $"{monthYear}. {monthNumber}.", R(x + 34, at.Y, keys - 68, 28), s.Ink, 13, true);
        bool any = monthSheet is { Top.Count: > 0 };
        c.Key("month.save", T("그림으로 저장", "Save picture"), R(x, at.Y + 40, keys, 32), SaveMonth, true, monthSheet != null);
        c.Key("month.tape", T("믹스테이프로", "Make a mixtape"), R(x, at.Y + 78, keys, 32), TapeMonth, false, ready && any && monthSheet!.Top.Any(t => t.Top.Song.Path.Length > 0),
            T("다섯 곡을 카드의 서랍에 테이프로 넣어요.", "The five songs as a tape in the drawer of the card."));
        c.Key("month.close", T("돌아가기", "Back"), R(x, at.Bottom - 32, keys, 32), () => syncMonth = false);
        if (syncWork != null) c.Text(syncLabel + "…", R(x, at.Y + 118, keys, 24), s.Subtle, 12);
    }
}
