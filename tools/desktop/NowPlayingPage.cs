using System.Runtime.InteropServices;
using DSiMusic;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

// The third page of the connections: the song this PC plays, on the DSi, and
// slips of paper that are written here and stuck there.
internal sealed partial class StudioForm
{
    private readonly NoteBox slipBox = new();
    private (string Family, float Size) slipFont;
    private Font? slipFace;
    private bool songPage;
    private SongRelay relay = null!;
    private SongLink? songLink;
    private IPcPlayers? players;
    private readonly SongWords songWords = new(PcPlayers.LengthOf);
    private Bitmap? songCover;
    private long songDrawn;
    private int slipColor;
    private bool historyThere;

    // Tests bring their own players and their own DSi, and never look at the real ones.
    internal Func<IPcPlayers?>? PlayersFrom;
    internal Func<ISongRoads>? RoadsFrom;
    internal Action<SongCommand>? VolumeFrom;
    internal bool SongSupported = PcPlayers.Supported;
    private bool SongShown => page == Sheet.Devices && songPage && !mini;
    private string? HistoryFolder => settingsPath == null ? null : Path.Combine(Path.GetDirectoryName(settingsPath)!, "songs");

    private void InitSong()
    {
        slipBox.AccessibleName = "Slip";
        slipBox.ReadOnly = false;
        slipBox.ScrollBars = ScrollBars.None;
        slipBox.MaxLength = Wire.NoteLimit;
        slipBox.ForeColor = Color.FromArgb(40, 34, 28);
        slipBox.TextChanged += (_, _) => Invalidate();
        slipBox.GotFocus += (_, _) => { focus = null; Invalidate(); };
        Controls.Add(slipBox);
        slipColor = Math.Clamp(prefs.SlipColor, 0, 4);
        relay = new(OnWindow, WordsOf, OwnCover);
        relay.Changed += () =>
        {
            songCover?.Dispose();
            songCover = relay.Cover is { } pixels ? SongCover.Show(pixels) : null;
            if (SongShown) Invalidate();
        };
        relay.Heard += KeepSong;
        historyThere = HistoryFolder is { } folder && SongHistory.Any(folder);
        SongSwitches();
    }
    private static SongCover.Pixels? OwnCover(string file, CancellationToken stop)
    {
        string title = "", artist = "", album = "";
        using var art = AlbumCover.Load(file, FileTags.Read(file, ref title, ref artist, ref album), stop, true);
        return art == null ? null : SongCover.From(art);
    }

    private void SongPage()
    {
        (usbPage, songPage) = (false, true);
        Go(Sheet.Devices);
    }

    private void OnWindow(Action action)
    {
        if (closing || !IsHandleCreated) return;
        try { BeginInvoke(() => { if (!closing && !IsDisposed) action(); }); }
        catch (InvalidOperationException) { } // handle destroyed during shutdown
    }

    // After a change of the two switches, and at the start.
    private void SongSwitches()
    {
        bool follow = SongSupported && (prefs.SongLink || prefs.SongHistory) && (!testing || PlayersFrom != null);
        if (follow) players ??= PlayersFrom != null ? PlayersFrom() : PcPlayers.Open();
        bool send = follow && prefs.SongLink && (!testing || RoadsFrom != null);
        if (send && songLink == null)
        {
            var made = songLink = new SongLink(new SongRoads(RoadsFrom?.Invoke() ?? new HidRoads(), new AirRoads(link)), Brand.Name);
            made.Counts(prefs.SongHistory);
            made.Asked += c => OnWindow(() => { if (songLink == made) SongAsked(c); });
            made.Changed += () => OnWindow(() => { if (SongShown) Invalidate(); });
            relay.Connect(made);
        }
        else if (!send && songLink is { } old)
        {
            relay.Connect(null);
            songLink = null;
            old.Dispose();
        }
        else if (send) songLink!.Counts(prefs.SongHistory);
        if (follow) return;
        relay.Stop();
        songCover?.Dispose();
        songCover = null;
        players?.Dispose();
        players = null;
    }
    private void EndSong()
    {
        relay.Finish();
        relay.Connect(null);
        songLink?.Dispose();
        songLink = null;
        players?.Dispose();
        players = null;
    }

    private void SongTick(long now)
    {
        if (players == null && songLink == null) return;
        relay.Step(SongLink.Now, OwnSong(), players?.Now);
        if (!SongShown || WindowState == FormWindowState.Minimized) return;
        // A DSi in one of its other modes is worth a hint.
        if (songLink?.State == SongLinkState.Searching && now >= nextDevicePoll) RefreshUsb();
        if (now - songDrawn < (relay.Status == SongStatus.Playing || songLink?.Progress < 1 ? 240 : 2000)) return;
        songDrawn = now;
        Invalidate(Rect(work));
    }

    // This program's own songs, as any other player tells its own.
    private PlayedState? OwnSong()
    {
        if (player == null || currentSong is not { } file || localTitle.Length == 0) return null;
        return new(new(SongRelay.Own, Brand.Name, localTitle, localArtist, localAlbum, null, file), playing ? SongStatus.Playing : SongStatus.Paused,
            SongCan.Pause | SongCan.Next | SongCan.Previous | (length.TotalSeconds >= 1 ? SongCan.Seek : 0), 0, player.Position.TotalMilliseconds, length.TotalMilliseconds);
    }

    // The list is copied here, the search runs on a worker.
    private Func<CancellationToken, SongLyrics?> WordsOf(PlayedSong song, uint ms)
    {
        if (song.File is { } file) return stop => SongLyrics.Load(file, stop);
        var library = music.Select(p => { var t = TrackInfo(p); return new SongWords.Track(p, t.Title, t.Artist); }).ToArray();
        string folder = prefs.LyricFolder;
        return stop => songWords.Find(song.Title, song.Artist, ms, library, folder, stop);
    }

    private void KeepSong(SongHistory.Entry song)
    {
        if (!prefs.SongHistory || HistoryFolder is not { } folder) return;
        try { SongHistory.Add(folder, song); historyThere = true; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Notify(T("들은 곡을 기록하지 못했어요. 폴더 권한을 확인하세요.", "Couldn't write the song history. Check folder permissions."), 9000);
        }
    }

    private void SongAsked(SongCommand command)
    {
        if (command.Kind == ReplyKind.NoteDone)
        {
            var (ko, en) = (NoteResult)command.Value switch
            {
                NoteResult.Saved => ("쪽지를 DSi 서랍에 붙였어요.", "Note saved in the drawer of your DSi."),
                NoteResult.Shown => ("쪽지가 DSi 화면에 나왔어요. 서랍에는 아직 넣지 못했어요.", "Note shown on your DSi, not in its drawer yet."),
                NoteResult.Refused => ("DSi가 쪽지를 받지 않았어요.", "Your DSi didn't take the note."),
                NoteResult.NoAnswer => ("DSi가 답하지 않아요. 붙었는지 화면을 봐 주세요.", "No answer. Check the screen of your DSi."),
                _ => ("연결이 끊겨 쪽지를 보내지 못했어요.", "Connection lost. The note wasn't sent.")
            };
            if ((NoteResult)command.Value is NoteResult.Saved or NoteResult.Shown) slipBox.Clear();
            Notify(T(ko, en));
            return;
        }
        if (command.Kind is ReplyKind.Volume or ReplyKind.Mute)
        {
            // That of the PC, whatever plays.
            if (VolumeFrom != null) VolumeFrom(command);
            else if (!testing) SongVolume.Press(command);
            return;
        }
        if (relay.Song is not { } song) return;
        if (song.App != SongRelay.Own) { players?.Do(command); return; }
        Try(() =>
        {
            switch (command.Kind)
            {
                case ReplyKind.Pause: PauseLocal(); break;
                case ReplyKind.Play: if (player != null && !playing && !loading) { player.Play(); playing = true; } break;
                case ReplyKind.Next: StepSong(1); break;
                case ReplyKind.Previous: StepSong(-1); break;
                case ReplyKind.Seek: if (length.TotalMilliseconds > 0) SeekLocal(command.Value / length.TotalMilliseconds); break;
            }
        });
        Invalidate();
    }

    private void StickSlip()
    {
        string text = slipBox.Text;
        if (songLink is not { } to || !SlipFits) return;
        if (!to.Note(slipColor, text)) { Notify(T("앞의 쪽지를 아직 보내고 있어요.", "The last note is still on its way.")); return; }
        Invalidate();
    }
    private bool SlipFits => Wire.NoteBytes(slipBox.Text) is > 0 and <= Wire.NoteLimit;

    private void PickLyricFolder()
    {
        Pick("song.words", [T("폴더 선택", "Choose folder"), T("보관함만", "Library only")], prefs.LyricFolder.Length > 0 ? 0 : 1, i =>
        {
            if (i == 0)
            {
                if (PickPath(prefs.LyricFolder, T(".lrc 파일이 있는 폴더", "Folder with .lrc files")) is not { } folder) return;
                prefs.LyricFolder = folder;
            }
            else prefs.LyricFolder = "";
            Remember();
            relay.SearchAgain();
        });
    }
    // This PC's part in the months that were brought together with a card. It goes from the card with the next merge.
    private bool ForgetMerged() => SyncFolder is { } folder && SyncHeard.Forget(folder);
    private void ClearHistory()
    {
        if (HistoryFolder is not { } folder || !ShowNotice(T("이 PC에 기록한 곡을 모두 지울까요?", "Delete all songs recorded on this PC?"), true)) return;
        // First this: after a cut the songs are still there, and so is the button.
        bool merged = ForgetMerged();
        SongHistory.Clear(folder);
        historyThere = SongHistory.Any(folder);
        Notify(merged ? T("기록을 지웠어요. 카드에서는 다음에 합칠 때 지워져요.", "Song history deleted. It goes from the card at the next merge.") :
            T("기록을 지웠어요.", "Song history deleted."));
        MonthRead();
    }

    // ---- The page ------------------------------------------------------------

    private (string State, string Detail) SongLines()
    {
        if (songLink == null) return (T("보내기 꺼짐", "Not sending"), T("켜면 제목, 표지, 가사가 DSi에 나와요.", "Title, cover and lyrics go to the DSi."));
        return songLink.State switch
        {
            SongLinkState.Linked => relay.Song == null ? (songLink.OnAir ? T("Wi-Fi로 연결됨", "Connected over Wi-Fi") : T("USB로 연결됨", "Connected over USB"), T("재생 중인 곡이 없어요.", "Nothing is playing.")) :
                (songLink.OnAir ? T("Wi-Fi로 보내는 중", "Sending over Wi-Fi") : T("USB로 보내는 중", "Sending over USB"),
                    songLink.OnAir && remote.Busy ? T("파일 전송이 끝나면 이어서 보내요.", "Goes on after the file transfer.") : (relay.Can & (SongCan.Pause | SongCan.Next)) != 0 ?
                    songLink.OnAir ? T("본체의 PC 리모컨에서 보고 넘길 수 있어요.", "See it and skip songs in PC remote on the DSi.") :
                    T("본체에서도 멈추거나 넘길 수 있어요.", "Pause and skip work from the DSi too.") : T("이 플레이어는 본체에서 조작할 수 없어요.", "This player can't be controlled from the DSi.")),
            SongLinkState.Calling => (T("DSi 찾음", "DSi found"), T("본체의 답을 기다려요.", "Waiting for it to answer.")),
            SongLinkState.Refused => (T("연결이 막힘", "Connection blocked"), T("다른 프로그램을 닫고 케이블을 다시 꽂으세요.", "Close other programs and plug the cable in again.")),
            SongLinkState.Unsteady => (T("전송이 자꾸 끊김", "Transfer keeps failing"), T("케이블을 다시 꽂아 보세요.", "Plug the cable in again.")),
            SongLinkState.Old => (T("본체 업데이트 필요", "DSi needs an update"), T("지금 본체 버전에는 곡 화면이 없어요.", "Its player has no song view yet.")),
            SongLinkState.Full => (T("본체 메모리 부족", "DSi is out of memory"), T("자리가 나면 다시 보내요.", "Tries again when there is room.")),
            _ => (T("DSi 대기", "No DSi yet"), SpeakerPresent ?
                T("본체 USB 메뉴에서 '리모컨과 곡 정보'를 켜세요.", "Turn on 'Remote and song info' in the USB menu of the DSi.") :
                T("본체를 USB 스피커나 Wi-Fi로 연결하세요.", "Connect it as a USB speaker or over Wi-Fi."))
        };
    }

    private RectangleF SlipArea()
    {
        var b = Body;
        float h = DeviceUnit;
        return R(b.Left + 15, b.Top + 66 + 262 * h, b.Width - 30 - 104, 66 * h);
    }
    private float DeviceUnit => Math.Clamp((Body.Height - 80) / 373, .79f, 1.38f);

    private void LayoutSlip()
    {
        if (relay == null) return;
        bool here = SongShown && SongSupported;
        if (here)
        {
            slipBox.Bounds = Rect(In(SlipArea(), 5));
            float size = MathF.Round((prefs.Blur ? 12 : 13) * zoom);
            string family = prefs.Blur && fonts.Installed("Gulim") ? "Gulim" : "Malgun Gothic";
            if (slipFont != (family, size))
            {
                var old = slipFace;
                slipFont = (family, size);
                slipBox.Font = slipFace = new Font(family, size, GraphicsUnit.Pixel);
                old?.Dispose();
            }
            slipBox.BackColor = paper[slipColor];
        }
        slipBox.Visible = here && slipBox.Height > 8;
    }

    private bool? SlipKey(Keys key)
    {
        if (!slipBox.Focused) return null;
        if (key == Keys.Escape) { ActiveControl = null; Focus(); Invalidate(); return true; }
        if (key == (Keys.Control | Keys.Enter)) { StickSlip(); return true; }
        if (key is Keys.Tab or (Keys.Tab | Keys.Shift))
        {
            // The slip lies between its colours and its key.
            ActiveControl = null;
            Focus();
            focus = key != Keys.Tab ? "slip.4" : At("slip.stick") != null ? "slip.stick" : "song.history";
            Invalidate();
            return true;
        }
        return key is >= Keys.F1 and <= Keys.F7 or (Keys.Control | Keys.M) or (Keys.Control | Keys.L) or (Keys.Control | Keys.Space) or
            Keys.MediaPlayPause or Keys.MediaNextTrack or Keys.MediaPreviousTrack || (key & Keys.Alt) != 0 ? null : false;
    }

    private void DrawSong(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        RectangleF At(float z, float high) => R(x, y + z * h, w, high * h);
        var (state, detail) = SongLines();
        bool linked = songLink?.State == SongLinkState.Linked;
        DrawConnectionStrip(c, At(0, 58), state, detail, !linked || relay.Song == null ? "—" : songLink!.Progress >= 1 ? T("완료", "Done") : $"{(int)(songLink.Progress * 100)}%",
            T("전송", "SENT"), linked);

        var row = At(65, 26);
        c.Check("song.send", T("지금 듣는 곡을 DSi에 보내기", "Send what I'm playing to the DSi"), R(x, row.Y, Math.Min(w, 290), row.Height), () =>
        {
            prefs.SongLink = !prefs.SongLink;
            SongSwitches();
            Remember();
        }, prefs.SongLink, T("지금 듣는 곡을 DSi에 보내기", "Send what I'm playing to the DSi"));

        DrawPlayed(c, At(97, 84));

        c.Text(T("가사 파일", "Lyric files"), R(x, y + 190 * h, 97, 31 * h), s.Ink, 13, true);
        string folder = Path.GetFileName(prefs.LyricFolder.TrimEnd('\\', '/')) is { Length: > 0 } name ? name : prefs.LyricFolder.Length > 0 ? prefs.LyricFolder : T("보관함에 있는 가사만", "From the library only");
        c.Combo("song.words", folder, R(x + 100, y + 190 * h, w - 100, 31 * h), PickLyricFolder);
        c.Line(x, y + 230 * h, x + w, y + 230 * h, s.Edge);

        // Five papers, then the slip itself.
        c.Text(T("쪽지 붙이기", "Stick a note"), R(x, y + 234 * h, 150, 25 * h), s.Ink, 15, true);
        var area = SlipArea();
        float side = Math.Min(20, 22 * h), top = y + 234 * h + (25 * h - side) / 2;
        string[] names = prefs.English ? ["Yellow", "Pink", "Blue", "Green", "Orange"] : ["노랑", "분홍", "하늘", "연두", "살구"];
        for (int i = 0; i < 5; i++)
        {
            int n = i;
            var box = R(area.Right - (5 - i) * (side + 5) + 5, top, side, side);
            c.Fill(box, paper[i]);
            c.Frame(box, n == slipColor ? s.Ink : Mix(paper[i], Color.Black, .35), n == slipColor ? 2 : 1);
            c.Hit("slip." + i, names[i], box, () => { slipColor = prefs.SlipColor = n; Remember(); LayoutSlip(); }, focusInk: Color.Black);
        }
        c.Fill(area, paper[slipColor]);
        c.Frame(area, Mix(paper[slipColor], Color.Black, .35));
        int bytes = Wire.NoteBytes(slipBox.Text);
        bool full = bytes > Wire.NoteLimit;
        // A Hangul syllable takes three bytes of the 400.
        string count = prefs.English ? $"{bytes} / {Wire.NoteLimit}" : $"{(bytes + 2) / 3} / {Wire.NoteLimit / 3}자";
        c.Mid(count, R(area.Right + 8, area.Y, x + w - area.Right - 8, 22 * h), full ? Skin.Hex(s.Dark ? "ffb26a" : "a44709") : s.Subtle, 12);
        bool under = songLink?.NoteUnderWay == true;
        c.Key("slip.stick", under ? T("보내는 중", "Sending") : T("붙이기", "Stick"), R(area.Right + 8, area.Bottom - 34 * h, x + w - area.Right - 8, 34 * h), StickSlip,
            true, linked && SlipFits && !under, T("DSi에 붙이기  ·  Ctrl+Enter", "Stick it on the DSi  ·  Ctrl+Enter"));

        var last = At(341, 32);
        c.Check("song.history", T("PC에서 들은 곡 기록", "Keep a history of PC songs"), R(x, last.Y, prefs.English ? 196 : 164, last.Height), () =>
        {
            relay.Finish();
            prefs.SongHistory = !prefs.SongHistory;
            SongSwitches();
            Remember();
        }, prefs.SongHistory, T("이달의 노래에 쓰여요. 카드에는 기록을 합칠 때만 들어가요.", "For the songs of the month. Goes to the card only when you merge."));
        float next = x + (prefs.English ? 202 : 170);
        c.Key("song.forget", T("기록 지우기", "Delete history"), R(next, last.Y, 112, last.Height), () => Try(ClearHistory), false, historyThere && syncWork == null);
        c.Right(T("합치기 전에는 이 PC에만 있어요.", "On this PC only until you merge."), R(next + 118, last.Y, x + w - next - 118, last.Height), s.Accent, 12, true);
    }

    // What the DSi shows: its cover, dot for dot, and the lines beside it.
    private void DrawPlayed(Canvas c, RectangleF r)
    {
        var s = skin;
        c.Grad(r, Mix(s.Background, s.Panel, .38), s.Panel);
        c.Frame(r, s.Edge);
        float side = r.Height - 12;
        var art = R(r.X + 6, r.Y + 6, side, side);
        if (relay.Song is not { } song)
        {
            c.Frame(art, Mix(s.Edge, s.Panel, .4));
            c.Mid(prefs.SongLink || prefs.SongHistory ? T("재생 중인 곡이 없어요", "Nothing is playing") : T("보내기가 꺼져 있어요", "Sending is off"),
                R(art.Right + 8, r.Y, r.Right - art.Right - 16, r.Height), s.Subtle, 13);
            return;
        }
        if (songCover != null) c.Image(songCover, art, pixel: zoom * side >= SongCover.Side * 1.5f);
        else { c.Fill(art, Mix(s.Panel, s.Background, .5)); c.Icon(0, art.X + (side - 24) / 2, art.Y + (side - 24) / 2, 24); }
        c.Frame(art, s.Edge);
        float left = art.Right + 12, wide = r.Right - left - 10, line = (r.Height - 12) / 4;
        c.Text(song.Title.Length > 0 ? song.Title : T("제목 없음", "Untitled"), R(left, r.Y + 5, wide, line + 2), s.Ink, 15, true);
        c.Text(song.Artist.Length > 0 ? song.Artist : T("가수 이름 없음", "Unknown artist"), R(left, r.Y + 7 + line, wide, line), s.Subtle, 12.5f);
        double at = relay.Position(SongLink.Now) / 1000, all = relay.Length / 1000d;
        string player = song.Player.Length > 0 ? song.Player + "  ·  " : "";
        string words = !relay.WordsKnown ? T("가사 찾는 중", "Looking for lyrics") : relay.Words is not { } found ? T("가사 없음", "No lyrics") :
            found.Timed ? T("가사 있음", "Lyrics found") : T("가사 있음 (시간 없음)", "Lyrics without times");
        c.Text(player + words, R(left, r.Y + 7 + 2 * line, wide, line), s.Subtle, 12);
        string time = all > 0 ? $"{Duration(at)} / {Duration(all)}" : Duration(at);
        if (relay.Status != SongStatus.Playing) time = T("멈춤", "Paused") + "  ·  " + time;
        float clockWidth = relay.Status != SongStatus.Playing ? 128 : 92;
        float y = r.Y + 7 + 3 * line;
        if (all > 0) c.Progress(R(left, y + (line - 7) / 2, Math.Max(20, wide - clockWidth - 8), 7), Math.Clamp(at / all, 0, 1));
        c.Right(time, R(r.Right - 10 - clockWidth, y, clockWidth, line), s.Ink, 12, false, "Tahoma");
    }
}
