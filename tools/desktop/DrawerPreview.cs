using System.Globalization;
using System.Runtime.InteropServices;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;
using MediaPlayer = System.Windows.Media.MediaPlayer;

namespace DsiMusic.Desktop;

// The chosen note of the drawer: its picture, film, sound, words or songs.
internal sealed partial class StudioForm
{
    private sealed class OpenedNote : IDisposable
    {
        public required Note Note;
        public byte[] Raw = [];
        public NoteText? Text;          // of a text file
        public string Words = "";       // of a diary page
        public Bitmap? Picture;
        public NoteFilm? Film;
        public NoteSound? Sound;
        public string? SoundFile;
        public TapeList? Tape;
        public string? Song;            // the song that was playing, where it is on this PC
        public Exception? Trouble;
        public void Dispose() { Picture?.Dispose(); Film?.Dispose(); }
    }
    private OpenedNote? opened;
    private CancellationTokenSource? noteOpening;
    private readonly NoteBox noteBox = new();
    private readonly ListBox songList = new TrackList();
    private Font? noteFace;
    private (string, float) noteFont;
    private bool editing, diaryWords;
    private readonly record struct SongRow(string Number, string Label, string By, string Length, string Path, bool Side)
    {
        public override string ToString() => Label;
    }

    // The edit window of Windows, with the scroll bar of the lists.
    private sealed class NoteBox : TextBox
    {
        public NoteBox()
        {
            Multiline = true;
            WordWrap = true;
            AcceptsReturn = true;
            ScrollBars = ScrollBars.Vertical;
            BorderStyle = BorderStyle.None;
            ReadOnly = true;
            Visible = false;
            HideSelection = false;
        }
        protected override void WndProc(ref Message m)
        {
            base.WndProc(ref m);
            if (m.Msg is not (0x85 or 0xf or 0x115 or 0x20a or 0x102 or 0x100) || !IsHandleCreated || Parent is not StudioForm desk || Width <= ClientSize.Width) return;
            int rows = Math.Max(1, ClientSize.Height / Math.Max(1, Font.Height)), lines = (int)SendMessage(Handle, 0xba, 0, 0), first = (int)SendMessage(Handle, 0xce, 0, 0);
            PaintRail(desk, Handle, Width, ClientSize.Width, Height, first, rows, lines);
        }
        [DllImport("user32.dll")] private static extern nint SendMessage(nint window, int message, nint w, nint l);
    }

    private void InitNotes()
    {
        noteBox.AccessibleName = "Note";
        Controls.Add(noteBox);
        songList.SelectionMode = SelectionMode.One;
        songList.Visible = false;
        songList.AllowDrop = false;
        Controls.Add(songList);
        songList.DrawItem += PaintSong;
        songList.DoubleClick += (_, _) => Try(PlayTapeSong);
        songList.KeyDown += (_, e) => { if (e.KeyCode == Keys.Enter) { Try(PlayTapeSong); e.SuppressKeyPress = true; } };
        noteBox.TextChanged += (_, _) => { if (editing) Invalidate(); };
        foreach (var control in new Control[] { noteBox, songList }) control.GotFocus += (_, _) => { focus = null; Invalidate(); };
    }

    // ---- Opening -----------------------------------------------------------

    private void ChosenChanged()
    {
        if (page != Sheet.Drawer || noteGuard) return;
        if (editing && opened != null && !Picked().Any(n => n.File == opened.Note.File) && !LeaveText())
        {
            // Stay with the words that are not saved yet.
            noteGuard = true;
            try
            {
                fileList.ClearSelected();
                for (int i = 0; i < fileList.Items.Count; i++)
                    if (fileList.Items[i] is NoteRow row && row.Note.File == opened.Note.File) fileList.SetSelected(i, true);
            }
            finally { noteGuard = false; }
            return;
        }
        OpenChosen();
    }

    private void OpenChosen()
    {
        if (page != Sheet.Drawer || editing) return;
        var next = Picked().FirstOrDefault();
        if (next != null && opened is { Trouble: null } o && o.Note.File == next.File && o.Note.Size == next.Size) { o.Note = next; return; }
        OpenNote(next);
    }

    private void CloseNote()
    {
        noteOpening?.Cancel();
        noteOpening = null;
        CloseVoice();
        editing = false;
        var old = opened;
        opened = null;
        old?.Dispose();
        noteBox.Visible = songList.Visible = false;
        noteBox.ReadOnly = true;
    }

    private async void OpenNote(Note? n)
    {
        noteOpening?.Cancel();
        CloseVoice();
        if (n == null || drawer is not { } store) { CloseNote(); Invalidate(); return; }
        using var stop = noteOpening = new CancellationTokenSource();
        var token = stop.Token;
        var here = music.ToArray();
        try
        {
            var next = await Task.Run(() => ReadNote(store, n, here, token));
            if (stop != noteOpening || closing || IsDisposed) { next.Dispose(); return; }
            var old = opened;
            opened = next;
            old?.Dispose();
            filmRuns = next.Film is { Count: > 1 } && prefs.Motion;
            bool end = next.Film != null && !filmRuns && n.Making;
            filmFrom = end ? next.Film!.Total - 1 : 0;
            filmStart = clock.ElapsedMilliseconds;
            filmPage = end ? next.Film!.Count - 1 : 0;
            FillNote();
            Invalidate();
        }
        catch (OperationCanceledException) { }
        finally { if (stop == noteOpening) noteOpening = null; }
    }

    private OpenedNote ReadNote(DrawerStore store, Note n, string[] here, CancellationToken stop)
    {
        var o = new OpenedNote { Note = n };
        try
        {
            string path = store.Full(n.File), end = Path.GetExtension(n.Name).ToLowerInvariant();
            string? second = DrawerStore.Second(n.File, n.Kind);
            if (second != null && !store.Taken(second)) second = null;
            if (n.Kind == NoteKind.Tape) o.Tape = TapeList.Read(DrawerStore.ReadSmall(path, DrawerStore.TapeLimit)) ?? throw new DrawerError("테이프 목록을 읽지 못했습니다.", "The tape could not be read.");
            else if (end is ".txt" or ".md")
            {
                o.Raw = DrawerStore.ReadSmall(path, 4 * DrawerStore.TextLimit);
                o.Text = NoteText.Read(o.Raw) ?? throw new DrawerError("글을 읽지 못했습니다.", "The text could not be read.");
            }
            else if (end == ".wav") { o.Sound = NoteSound.Read(path, stop); o.SoundFile = path; }
            else if (end is ".png" or ".gif" or ".jpg" or ".jpeg")
            {
                byte[] raw = DrawerStore.ReadSmall(path, NotePicture.Limit);
                if (end == ".gif") o.Film = NoteFilm.Open(raw);
                if (o.Film == null) o.Picture = NotePicture.Load(raw) ?? throw new DrawerError("그림을 읽지 못했습니다.", "The picture could not be read.");
                if (n.Kind == NoteKind.Diary && second != null)
                    try { o.Words = NoteText.Read(DrawerStore.ReadSmall(store.Full(second), 4 * DrawerStore.TextLimit))?.Text ?? ""; }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
                if (o.Film != null && second != null) o.SoundFile = store.Full(second);
            }
            stop.ThrowIfCancellationRequested();
            if (n.Song.Length > 0 || n.Title.Length > 0) o.Song = SongOnPc(store, here, n.Song, false, n.Title, n.Artist);
        }
        catch (OperationCanceledException) { o.Dispose(); throw; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or OutOfMemoryException or ExternalException) { o.Trouble = e; }
        return o;
    }

    private void FillNote()
    {
        if (opened is not { } o) return;
        noteBox.ReadOnly = true;
        editing = false;
        string words = o.Text?.Text ?? o.Words;
        noteBox.Text = words.Replace("\n", "\r\n");
        noteBox.Select(0, 0);
        noteBox.ScrollToCaret();
        songList.BeginUpdate();
        songList.Items.Clear();
        if (o.Tape is { } t)
        {
            void Side(string name, int from, int to)
            {
                int total = 0;
                for (int i = from; i < to; i++) total = Math.Min(total + t.Songs[i].Seconds, 100_000_000);
                if (name.Length > 0) songList.Items.Add(new SongRow("", name, "", total > 0 ? Duration(total) : "", "", true));
                for (int i = from; i < to && i < 5000; i++)
                {
                    var s = t.Songs[i];
                    songList.Items.Add(new SongRow((i - from + 1).ToString(CultureInfo.InvariantCulture), s.Title.Length > 0 ? s.Title : Path.GetFileNameWithoutExtension(s.Path), s.Artist, s.Seconds > 0 ? Duration(s.Seconds) : "", s.Path, false));
                }
            }
            if (t.Split >= t.Songs.Count) Side(t.Kind is "CD" or "" ? "" : T("A면", "Side A"), 0, t.Songs.Count);
            else { Side(T("A면", "Side A"), 0, t.Split); Side(T("B면", "Side B"), t.Split, t.Songs.Count); }
        }
        songList.EndUpdate();
        LayoutFiles();
    }

    // ---- The song of that time -----------------------------------------------

    // On the PC first, by its path or its tags; then on the card itself.
    private string? SongOnPc(DrawerStore store, string[] here, string song, bool tape, string title = "", string artist = "")
    {
        string? card = store.OnCard(song, tape);
        if (card != null)
        {
            string below = Path.GetRelativePath(store.Card, card), end = Path.DirectorySeparatorChar + below;
            string? exact = Array.Find(here, h => h.Equals(card, StringComparison.OrdinalIgnoreCase)) ?? Array.Find(here, h => h.EndsWith(end, StringComparison.OrdinalIgnoreCase));
            if (exact != null) return exact;
        }
        if (title.Length > 0)
            foreach (string h in here)
            {
                var (name, by, _) = TrackInfo(h);
                if (name.Equals(title, StringComparison.OrdinalIgnoreCase) && (artist.Length == 0 || by.Equals(artist, StringComparison.OrdinalIgnoreCase))) return h;
            }
        if (card != null)
        {
            string name = Path.DirectorySeparatorChar + Path.GetFileName(card);
            if (Array.Find(here, h => h.EndsWith(name, StringComparison.OrdinalIgnoreCase)) is { } same) return same;
        }
        return card != null && File.Exists(card) ? card : null;
    }

    private void ShowSong(string path)
    {
        if (!music.Contains(path, StringComparer.OrdinalIgnoreCase)) return;
        if (!LeaveText()) return;
        if (musicFilter.Length > 0) SetMusicFilter("");
        Go(Sheet.Music);
        fileList.ClearSelected();
        SelectPath(path);
    }
    private void PlaySong(string path, uint at)
    {
        CloseVoice();
        PlayLocal(path);
        // The place in the song where the note was made.
        startAt = at is Note.Unknown or 0 ? 0 : at / 1000.0;
    }
    private void PlayTapeSong()
    {
        if (drawer is not { } store || songList.SelectedItem is not SongRow { Side: false } row) return;
        if (SongOnPc(store, music.ToArray(), row.Path, true, row.Label, row.By) is { } path && TransferPaths.Audio(path)) PlaySong(path, 0);
        else Notify(T("이 PC에 없는 곡입니다.", "That song is not on this PC."));
    }
    private void TapeToMusic()
    {
        if (drawer is not { } store || opened?.Tape is not { } tape) return;
        var here = music.ToArray();
        string[] found = [];
        int all = tape.Songs.Count;
        Task.Run(() =>
        {
            foreach (var s in tape.Songs)
                if (SongOnPc(store, here, s.Path, true, s.Title, s.Artist) is { } path && TransferPaths.Audio(path)) found = [.. found, path];
            OnUi(() => Try(() =>
            {
                if (found.Length == 0) { Notify(T("이 PC에 있는 곡이 없습니다.", "None of the songs are on this PC.")); return; }
                AddFiles(found, Sheet.Music);
                var wanted = found.ToHashSet(StringComparer.OrdinalIgnoreCase);
                fileList.ClearSelected();
                for (int i = 0; i < fileList.Items.Count; i++)
                    if (fileList.Items[i] is Row row && wanted.Contains(row.Path)) fileList.SetSelected(i, true);
                Notify(T($"테이프 {all}곡 가운데 {found.Length}곡", $"{found.Length} of {all} songs"));
            }));
        });
    }

    // ---- Films and recordings ----------------------------------------------------

    private MediaPlayer? voice;
    private bool voiceOn, filmRuns;
    private double startAt, voiceAt;
    private long filmStart, lastVoice;
    private int filmFrom, filmPage;

    private void CloseVoice()
    {
        var old = voice;
        voice = null;
        voiceOn = false;
        voiceAt = 0;
        old?.Close();
    }
    private int FilmTime(long now) => opened?.Film is not { } film ? 0 : voiceOn && voice != null ? (int)Math.Min(film.Total - 1, voice.Position.TotalMilliseconds % film.Total) :
        filmRuns ? (int)((filmFrom + now - filmStart) % film.Total) : filmFrom;

    private void ToggleFilm()
    {
        int at = FilmTime(clock.ElapsedMilliseconds);
        if (voiceOn) StopVoice();
        filmFrom = at;
        filmStart = clock.ElapsedMilliseconds;
        filmRuns = !filmRuns;
    }
    private void StopVoice()
    {
        if (voice != null) { voiceAt = voice.Position.TotalSeconds; voice.Pause(); }
        voiceOn = false;
    }
    private void ToggleVoice()
    {
        if (opened?.SoundFile is not { } path) return;
        if (voiceOn)
        {
            if (opened.Film != null) { filmFrom = FilmTime(clock.ElapsedMilliseconds); filmStart = clock.ElapsedMilliseconds; }
            StopVoice();
            return;
        }
        if (!File.Exists(path)) throw new IOException(T("녹음 파일이 없습니다.", "The recording is gone."));
        PauseLocal();
        if (opened.Film != null) { voiceAt = 0; filmRuns = true; }
        if (voice == null)
        {
            var next = voice = new MediaPlayer { Volume = LocalGain, IsMuted = muted || testing };
            next.MediaOpened += (_, _) =>
            {
                if (closing || next != voice) return;
                if (!next.HasAudio) { VoiceFailed(); return; }
                next.Position = TimeSpan.FromSeconds(voiceAt);
                if (voiceOn) next.Play();
            };
            next.MediaEnded += (_, _) =>
            {
                if (closing || next != voice) return;
                next.Stop();
                voiceOn = false;
                voiceAt = 0;
                filmFrom = 0;
                filmStart = clock.ElapsedMilliseconds;
                Invalidate();
            };
            // Windows answers so when there is no loudspeaker, headphone or screen with sound.
            next.MediaFailed += (_, e) => { if (next == voice && !closing) VoiceFailed(e.ErrorException?.HResult == unchecked((int)0xC00D11BA)); };
            voiceOn = true;
            next.Open(new Uri(path, UriKind.Absolute));
        }
        else { voice.Volume = LocalGain; voice.IsMuted = muted || testing; voice.Position = TimeSpan.FromSeconds(voiceAt); voice.Play(); voiceOn = true; }
    }
    private void VoiceFailed(bool silent = false)
    {
        CloseVoice();
        Notify(silent ? T("PC에 소리를 낼 장치가 없습니다. 스피커나 이어폰을 확인하세요.", "The PC has no sound output. Check the speakers or headphones.")
            : T("이 소리는 PC에서 열 수 없습니다.", "This sound can't be opened on the PC."), 9000);
    }
    private double VoiceTime => voiceOn && voice != null ? voice.Position.TotalSeconds : voiceAt;
    private void SeekNote(double part)
    {
        if (opened is not { } o) return;
        if (o.Film is { } film && !voiceOn)
        {
            filmFrom = Math.Clamp((int)(part * film.Total), 0, film.Total - 1);
            filmStart = clock.ElapsedMilliseconds;
            filmPage = film.PageAt(filmFrom);
        }
        else
        {
            double total = o.Film != null ? o.Film.Total / 1000.0 : o.Sound?.Seconds ?? 0;
            voiceAt = Math.Clamp(part, 0, .999) * total;
            if (voice != null) voice.Position = TimeSpan.FromSeconds(voiceAt);
        }
        Invalidate();
    }

    private bool NotesMove => page == Sheet.Drawer && !mini && (voiceOn || filmRuns && opened?.Film != null);
    private void NotesTick(long now)
    {
        if (!NotesMove || opened is not { } o) return;
        bool draw = voiceOn && now - lastVoice >= 90;
        if (o.Film is { } film)
        {
            int next = film.PageAt(FilmTime(now));
            draw |= next != filmPage;
            filmPage = next;
        }
        if (!draw) return;
        lastVoice = now;
        var at = Parts();
        Invalidate(Rect(RectangleF.Union(at.View, at.Tools)));
    }

    // ---- Words -----------------------------------------------------------------

    private bool NoteTools => opened is { Trouble: null } o && (o.Film != null || o.Sound != null || o.Tape != null || o.Words.Length > 0 || o.Text != null);
    private bool NoteSong => !noteLarge && opened is { } o && (o.Note.Title.Length > 0 || o.Note.Song.Length > 0) && o.Note.Kind is not (NoteKind.Tape or NoteKind.Stamp);
    private bool WordsShown => opened is { Trouble: null } o && (o.Text != null && o.Picture == null || o.Words.Length > 0 && diaryWords);
    private bool Unsaved => editing && opened?.Text is { } t && noteBox.Text.Replace("\r\n", "\n") != t.Text;

    private void EditText()
    {
        if (opened?.Text is not { Safe: true } || opened.Note.Trashed) return;
        editing = true;
        noteBox.ReadOnly = false;
        ColorNotes();
        noteBox.Focus();
        noteBox.Select(noteBox.TextLength, 0);
    }
    private void StopEditing()
    {
        if (!editing) return;
        FillNote();
        ColorNotes();
        Focus();
        Invalidate();
    }
    private void SaveText()
    {
        if (!editing || opened is not { Text: not null } o || drawer is not { } store) return;
        try { o.Raw = store.Write(o.Note.File, o.Raw, noteBox.Text); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify(NoteError(e), 9000); return; }
        o.Text = NoteText.Read(o.Raw)!;
        o.Note.Size = o.Raw.Length;
        o.Note.Words = o.Text.Text;
        o.Note.Head = NoteWords.First(o.Text.Text);
        editing = false;
        noteBox.ReadOnly = true;
        ColorNotes();
        fileList.Invalidate();
        Notify(T("저장했습니다.", "Saved."), 3000);
        Invalidate();
    }
    /// <summary>False: there are words that are not saved, and the user wants to stay.</summary>
    private bool LeaveText()
    {
        if (!editing) return true;
        if (Unsaved && !ShowNotice(T("고친 글을 저장하지 않고 닫을까요?", "Close without saving the changes?"), true)) return false;
        StopEditing();
        return true;
    }

    // ---- Drawing ---------------------------------------------------------------

    private void LayoutNote()
    {
        bool here = page == Sheet.Drawer && !mini && drawer != null && notesRead;
        var at = Parts();
        bool words = here && WordsShown, songs = here && opened is { Trouble: null, Tape: not null };
        if (words)
        {
            noteBox.Bounds = Rect(R(at.View.X + 7, at.View.Y + 6, at.View.Width - 8, at.View.Height - 9));
            // Letters of 12 dots like the rest, or the smooth face of the sharp view.
            float size = prefs.Blur ? 12 : 13;
            string family = prefs.Blur && fonts.Installed("Gulim") ? "Gulim" : "Malgun Gothic";
            size = MathF.Round(size * zoom);
            // The faces of the painter come and go; the window keeps its own.
            if (noteFont != (family, size))
            {
                var old = noteFace;
                noteFont = (family, size);
                noteBox.Font = noteFace = new Font(family, size, GraphicsUnit.Pixel);
                old?.Dispose();
            }
        }
        if (songs)
        {
            songList.Bounds = Rect(R(at.View.X + 2, at.View.Y + 46, at.View.Width - 4, at.View.Height - 48));
            songList.ItemHeight = Math.Max(12, (int)Math.Round(zoom * 22));
        }
        noteBox.Visible = words && noteBox.Height > 8;
        songList.Visible = songs && songList.Height > 8;
        ColorNotes();
    }

    private Color NotePaper => opened?.Note is { Kind: NoteKind.Sticky } n ? paper[n.Color % 5] :
        skin.Id switch { "luna" => Color.White, "classicamp" => Color.Black, _ => Mix(skin.Panel, skin.Dark ? Color.Black : Color.White, .57) };
    private void ColorNotes()
    {
        noteBox.BackColor = NotePaper;
        noteBox.ForeColor = opened?.Note.Kind == NoteKind.Sticky ? Color.FromArgb(40, 34, 28) : skin.Ink;
        songList.BackColor = skin.Id switch { "luna" => Color.White, "classicamp" => Color.Black, _ => skin.Panel };
        songList.ForeColor = skin.Ink;
    }

    private string LongDate(uint minutes)
    {
        if (DrawerStore.Clock(minutes) is not { } d) return "";
        return prefs.English ? d.ToString("ddd d MMM yyyy  HH:mm", CultureInfo.InvariantCulture) :
            d.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) + $" ({"일월화수목금토"[(int)d.DayOfWeek]}) " + d.ToString("HH:mm", CultureInfo.InvariantCulture);
    }
    private string Sky(int weather) => weather is < 1 or > 5 ? "" : (prefs.English ? new[] { "Sunny", "Cloudy", "Rain", "Snow", "Wind" } : ["맑음", "흐림", "비", "눈", "바람"])[weather - 1];

    private void DrawNote(Canvas c, NoteParts at)
    {
        var s = skin;
        c.Header(at.Head);
        c.Frame(at.Head, s.Edge);
        c.Fill(at.View, NotePaper);
        c.Frame(at.View, s.Edge);
        if (opened is not { } o) return;
        var n = o.Note;
        int many = fileList.SelectedItems.Count;
        float x = at.Head.X + 9, w = at.Head.Width - 14, back = noteLarge ? 78 : 0;
        string kind = many > 1 ? T($"{many}개 선택", $"{many} selected") : DrawerCopy.KindName(n, prefs.English), date = LongDate(n.Date), sky = Sky(n.Weather);
        float kw = fonts.Measure(kind, 12, true) + 10;
        c.Text(kind, R(x, at.Head.Y, Math.Min(w, kw), 25), s.Tab, 12, true);
        if (noteLarge) c.Key("note.small", T("목록으로", "Back"), R(at.Head.Right - 76, at.Head.Y + 2, 74, 21), () => Enlarge(false), size: 11.5f);
        if (n.Kind is NoteKind.Tape or NoteKind.Stamp)
        {
            date = Path.GetFileNameWithoutExtension(n.Name);
            if (date == o.Tape?.Title) date = "";
        }
        if (fonts.Measure(date + "   " + sky, 12, false) <= w - kw - back && sky.Length > 0) date += "   " + sky;
        c.Right(date, R(x + kw, at.Head.Y, w - kw - back, 25), s.Tab, 12);
        DrawNoteView(c, at);
        if (o.Trouble == null && !WordsShown && o.Tape == null && (o.Picture != null || o.Film != null) && !noteLarge)
            c.Hit("note.large", T("크게 보기", "Enlarge"), at.View, () => Enlarge(true));
        DrawNoteTools(c, at.Tools);
        if (NoteSong) DrawNoteSong(c, at.Song, o);
    }

    // Only what moves; also drawn alone.
    private void DrawNoteView(Canvas c, NoteParts at)
    {
        if (opened is not { } o) return;
        var s = skin;
        var view = In(at.View, 1);
        if (o.Trouble != null) { c.Mid(NoteError(o.Trouble), In(view, 8), s.Subtle, 12); return; }
        if (WordsShown) return;
        if (o.Tape is { } tape) { DrawTapeHead(c, view, tape); return; }
        if (o.Sound != null) { DrawWave(c, view, o.Sound); return; }
        Image? image = o.Picture;
        if (o.Film != null)
            try { image = o.Film.Show(filmPage); } catch (Exception e) when (e is ArgumentException or ExternalException) { }
        if (image is not Bitmap picture) { c.Mid(T("이 파일은 미리 볼 수 없습니다.", "No preview for this file."), In(view, 8), s.Subtle, 12); return; }
        c.Fill(view, NotePaper);
        // Whole dots when there is room for them, else as large as it fits.
        float room = Math.Min((view.Width - 10) / picture.Width, (view.Height - 10) / picture.Height) * zoom;
        bool whole = room >= 1;
        float k = (whole ? MathF.Min(MathF.Floor(room), n_Large(o.Note)) : room) / zoom, w = picture.Width * k, h = picture.Height * k;
        var box = R(MathF.Round((view.X + (view.Width - w) / 2) * zoom) / zoom, MathF.Round((view.Y + (view.Height - h) / 2) * zoom) / zoom, w, h);
        c.Fill(R(box.X + 2, box.Y + 2, w, h), A(Color.Black, 60));
        c.Fill(box, Color.White);
        c.Image(picture, box, pixel: whole);
        c.Frame(In(box, -1), A(Color.Black, 120));
        // A stamp is a small thing, also on a large screen.
        static float n_Large(Note n) => n.Kind == NoteKind.Stamp ? 3 : 8;
    }

    private void DrawWave(Canvas c, RectangleF view, NoteSound sound)
    {
        var s = skin;
        c.Fill(view, NotePaper);
        float h = Math.Min(110, view.Height - 24), mid = view.Y + view.Height / 2, x = view.X + 12, w = view.Width - 24;
        int bars = Math.Clamp((int)(w / 3), 8, NoteSound.Columns);
        double part = Math.Clamp(VoiceTime / sound.Seconds, 0, 1);
        var rest = Mix(s.Subtle, NotePaper, .35);
        c.Line(x, mid, x + w, mid, A(s.Edge, 160));
        for (int i = 0; i < bars; i++)
        {
            int peak = 0;
            for (int k = i * NoteSound.Columns / bars; k < (i + 1) * NoteSound.Columns / bars; k++) peak = Math.Max(peak, sound.Peaks[k]);
            float half = Math.Max(1, MathF.Round(peak / 127f * h / 2));
            c.Fill(R(x + i * w / bars, mid - half, 2, 2 * half), (double)i / bars < part ? s.Accent : rest);
        }
        if (part > 0) c.Fill(R(x + (float)part * w, mid - h / 2, 1, h), s.Ink);
    }

    // The colours of the shells: black, blue, white, maroon.
    private static readonly Color[] shells = [Color.FromArgb(44, 44, 50), Color.FromArgb(48, 92, 164), Color.FromArgb(226, 226, 220), Color.FromArgb(122, 36, 58)];
    private void DrawTapeHead(Canvas c, RectangleF view, TapeList tape)
    {
        var s = skin;
        var head = R(view.X, view.Y, view.Width, 44);
        c.Fill(head, Mix(s.Panel, s.Background, .3));
        c.Line(head.X, head.Bottom, head.Right, head.Bottom, s.Edge);
        var box = R(head.X + 8, head.Y + 9, 40, 26);
        var shell = shells[tape.Color & 3];
        if (tape.Kind == "CD")
        {
            c.Dot(R(box.X + 7, box.Y, 26, 26), Mix(shell, Color.Black, .35));
            c.Dot(R(box.X + 8, box.Y + 1, 24, 24), Mix(shell, Color.White, .15));
            c.Dot(R(box.X + 15, box.Y + 8, 10, 10), Color.FromArgb(200, 204, 210));
            c.Dot(R(box.X + 18, box.Y + 11, 4, 4), s.Panel);
        }
        else
        {
            c.Fill(box, Mix(shell, Color.Black, .45));
            c.Fill(In(box, 1), shell);
            c.Fill(R(box.X + 4, box.Y + 3, 32, 15), Color.FromArgb(244, 240, 226));
            c.Fill(R(box.X + 4, box.Y + 6, 32, 1), Color.FromArgb(206, 82, 66));
            foreach (int dx in new[] { 11, 23 }) { c.Dot(R(box.X + dx, box.Y + 9, 6, 6), Color.FromArgb(60, 60, 66)); c.Dot(R(box.X + dx + 2, box.Y + 11, 2, 2), Color.White); }
            c.Fill(R(box.X + 9, box.Bottom - 6, 22, 5), Mix(shell, Color.Black, .25));
        }
        int total = 0;
        foreach (var song in tape.Songs) total = Math.Min(total + song.Seconds, 100_000_000);
        string title = tape.Title.Length > 0 ? tape.Title : opened?.Note is { } n ? Path.GetFileNameWithoutExtension(n.Name) : "";
        string about = string.Join("  ·  ", new[] { tape.Kind, SongCount(tape.Songs.Count), total > 0 ? Duration(total) : "", tape.Date }.Where(v => v.Length > 0));
        c.Text(title, R(head.X + 58, head.Y + 4, head.Width - 64, 20), s.Ink, 13, true);
        c.Text(about, R(head.X + 58, head.Y + 23, head.Width - 64, 16), s.Subtle, 11.5f);
    }

    private void PaintSong(object? sender, DrawItemEventArgs e)
    {
        if (e.Index < 0 || e.Index >= songList.Items.Count || songList.Items[e.Index] is not SongRow row) return;
        var old = e.Graphics.Save();
        e.Graphics.TranslateTransform(e.Bounds.X, e.Bounds.Y);
        var c = new Canvas(e.Graphics, skin, fonts, zoom, null, null, null);
        float w = e.Bounds.Width / zoom, h = e.Bounds.Height / zoom;
        bool selected = (e.State & DrawItemState.Selected) != 0;
        RowBack(c, R(0, 0, w, h), selected, !row.Side && e.Index % 2 != 0);
        Color ink = selected ? skin.Select : skin.Ink, sub = selected ? skin.Select : skin.Subtle;
        float time = row.Length.Length > 5 ? 52 : 40;
        if (row.Side)
        {
            c.Text(row.Label, R(8, 0, w - 60, h), selected ? ink : skin.Accent, 12, true);
            c.Fill(R(4, h - 1, w - 8, 1), A(skin.Edge, 150));
        }
        else
        {
            c.Right(row.Number, R(0, 0, 24, h), sub, 11, false, "Tahoma");
            float room = w - 34 - time, name = Math.Min(room, fonts.Measure(row.Label, 12, false) + 2);
            c.Text(row.Label, R(31, 0, name, h), ink, 12);
            if (row.By.Length > 0 && room - name > 30) c.Text(row.By, R(31 + name + 10, 0, room - name - 12, h), sub, 11.5f);
        }
        c.Right(row.Length, R(w - time - 5, 0, time, h), sub, 11.5f, false, "Tahoma");
        e.Graphics.Restore(old);
    }

    private void DrawNoteTools(Canvas c, RectangleF r)
    {
        if (r.Height < 1 || opened is not { } o) return;
        var s = skin;
        float y = r.Y + 4;
        if (o.Text != null)
        {
            if (editing)
            {
                c.Key("note.save", T("저장", "Save"), R(r.X, y, 70, 25), SaveText, Unsaved, Unsaved, T("글 저장   Ctrl+S", "Save the text   Ctrl+S"), 12);
                c.Key("note.cancel", T("취소", "Cancel"), R(r.X + 74, y, 70, 25), () => LeaveText(), size: 12);
            }
            else if (!o.Note.Trashed)
                c.Key("note.edit", T("고치기", "Edit"), R(r.X, y, 76, 25), EditText, false, o.Text.Safe && noteWork == null, size: 12);
            if (!editing) DrawMemoKey(c, o, R(r.X + (o.Note.Trashed ? 0 : 80), y, 62, 25));
            int letters = editing ? noteBox.TextLength : o.Text.Text.Length;
            c.Right(T($"{letters:N0}자", $"{letters:N0} letters"), R(r.X + 154, y, r.Width - 156, 25), s.Subtle, 11.5f);
        }
        else if (o.Tape != null)
            c.Key("note.songs", T("내 음악에 추가", "Add to my music"), R(r.X, y, Math.Min(126, r.Width), 25), TapeToMusic, false, o.Tape.Songs.Count > 0, T("PC나 카드에 있는 곡을 내 음악에 넣습니다.", "Add the songs found on the PC or the card."), 12);
        else if (o.Film is { } film)
        {
            bool sound = o.SoundFile != null;
            c.Key("note.play", filmRuns ? T("멈춤", "Pause") : T("재생", "Play"), R(r.X, y, 56, 25), ToggleFilm, size: 12);
            if (sound) c.Key("note.sound", voiceOn ? T("소리 끄기", "Mute") : T("소리 듣기", "Sound"), R(r.X + 60, y, 70, 25), ToggleVoice, voiceOn, size: 12);
            float left = r.X + (sound ? 142 : 68);
            int at = FilmTime(clock.ElapsedMilliseconds);
            c.Slider("note.seek", T("쪽", "Page"), R(left, y + 2, r.Right - left - 64, 21), (double)at / film.Total, SeekNote, film.Count > 1, true);
            c.Right($"{filmPage + 1} / {film.Count}", R(r.Right - 58, y, 56, 25), s.Subtle, 11.5f, false, "Tahoma");
        }
        else if (o.Sound is { } wave)
        {
            c.Key("note.play", voiceOn ? T("멈춤", "Pause") : T("재생", "Play"), R(r.X, y, 60, 25), ToggleVoice, size: 12);
            double at = Math.Min(VoiceTime, wave.Seconds);
            c.Slider("note.seek", T("재생 위치", "Seek"), R(r.X + 72, y + 2, r.Width - 72 - 84, 21), at / wave.Seconds, SeekNote, true, true);
            c.Right(Duration(at) + " / " + Duration(Math.Ceiling(wave.Seconds)), R(r.Right - 80, y, 78, 25), s.Subtle, 11.5f, false, "Tahoma");
        }
        else if (o.Words.Length > 0)
        {
            c.Key("note.picture", T("그림", "Picture"), R(r.X, y, 62, 25), () => { diaryWords = false; LayoutFiles(); }, !diaryWords, size: 12);
            c.Key("note.words", T("글", "Text"), R(r.X + 64, y, 62, 25), () => { diaryWords = true; if (noteLarge) Enlarge(false); else LayoutFiles(); }, diaryWords, size: 12);
        }
    }

    private void DrawNoteSong(Canvas c, RectangleF r, OpenedNote o)
    {
        var s = skin;
        var n = o.Note;
        c.Line(r.X, r.Y + 5, r.Right, r.Y + 5, s.Edge);
        c.Line(r.X, r.Y + 6, r.Right, r.Y + 6, A(Color.White, s.Dark ? 36 : 155));
        bool play = o.Song != null && TransferPaths.Audio(o.Song) && !USB, library = o.Song != null && music.Contains(o.Song, StringComparer.OrdinalIgnoreCase);
        float end = r.Right - (play ? 70 : 0);
        var area = R(r.X, r.Y + 8, end - r.X - 4, r.Height - 9);
        if (library && c.Over("note.song")) c.Fill(area, A(s.Accent, 24));
        c.Icon(0, r.X + 5, r.Y + 15, 20);
        string title = n.Title.Length > 0 ? n.Title : Path.GetFileNameWithoutExtension(n.Song);
        string at = n.At is Note.Unknown or 0 ? "" : Duration(n.At / 1000.0);
        string by = string.Join("  ·  ", new[] { n.Artist, at }.Where(v => v.Length > 0));
        c.Text(title, R(r.X + 33, r.Y + 8, end - r.X - 38, 18), library && c.Over("note.song") ? s.Accent : s.Ink, 12.5f, true);
        c.Text(by.Length > 0 ? by : T("그때 듣던 노래", "Playing at that time"), R(r.X + 33, r.Y + 25, end - r.X - 38, 15), s.Subtle, 11.5f);
        if (library) c.Hit("note.song", T("내 음악에서 보기", "Show in my music"), area, () => ShowSong(o.Song!));
        if (play) c.Key("note.listen", T("듣기", "Listen"), R(r.Right - 66, r.Y + 13, 66, 25), () => PlaySong(o.Song!, n.At), size: 12);
    }

    // ---- Keys ------------------------------------------------------------------

    private void OpenPicked()
    {
        if (opened is not { } o) return;
        if (o.Text is { Safe: true } && !o.Note.Trashed) EditText();
        else if (o.Sound != null) ToggleVoice();
        else if (o.Picture != null || o.Film != null) Enlarge(true);
        Invalidate();
    }

    private void Enlarge(bool on)
    {
        if (!LeaveText()) return;
        noteLarge = on;
        LayoutDesk();
        ShowFiles();
        if (on) Focus(); else fileList.Focus();
    }
    private void StepNote(int by)
    {
        int at = fileList.SelectedIndex + by;
        if (fileList.Items.Count == 0 || at < 0 || at >= fileList.Items.Count) return;
        noteGuard = true;
        try { fileList.ClearSelected(); fileList.SelectedIndex = at; }
        finally { noteGuard = false; }
        OpenChosen();
    }

    // True: done here. False: for the edit window. Null: a key of the player.
    private bool? NoteKey(Keys key)
    {
        if (key == (Keys.Control | Keys.F)) { Try(SearchNotes); return true; }
        if (editing && key == (Keys.Control | Keys.S)) { if (Unsaved) SaveText(); return true; }
        if (key == Keys.Escape)
        {
            if (editing) { LeaveText(); return true; }
            if (noteLarge) { Enlarge(false); return true; }
            if (noteQuery.Length > 0) { SetNoteQuery(""); return true; }
            return null;
        }
        if (noteBox.Focused && key is not (Keys.Tab or (Keys.Tab | Keys.Shift) or >= Keys.F1 and <= Keys.F7) && (key & Keys.Alt) == 0 &&
            key is not ((Keys.Control | Keys.M) or (Keys.Control | Keys.L) or (Keys.Control | Keys.Space))) return false;
        if (noteLarge && key is (Keys.Left or Keys.Right or Keys.Up or Keys.Down)) { StepNote(key is Keys.Left or Keys.Up ? -1 : 1); return true; }
        return null;
    }
}
