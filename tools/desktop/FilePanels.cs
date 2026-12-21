using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private static readonly string[] Presets = MediaWorker.Presets;
    private string[] PresetLabels() => prefs.English ?
        ["Balanced · 256 / 15 fps","Compact · 208 / 15 fps","Light · 192 / 12 fps","Smooth · 192 / 24 fps",
         "Detail · 256 / 18 fps","H.264 · 256 / 15 fps","MP4 · 224 / 15 fps","Keep video · MKV / AAC"] :
        ["기본 · 256 / 15 fps","용량 절약 · 208 / 15 fps","저부하 · 192 / 12 fps","부드럽게 · 192 / 24 fps",
         "고화질 · 256 / 18 fps","H.264 · 256 / 15 fps","MP4 · 224 / 15 fps","원본 영상 유지 · MKV / AAC"];
    private void DrawFiles(Canvas c)
    {
        bool receive = page == Sheet.Receive, transcode = page == Sheet.Convert;
        var s = skin;
        var table = Table;
        float x = table.Left, w = table.Width, r = table.Right, y = Body.Top;
        var selected = Selected();
        string title = page switch
        {
            Sheet.Music => T("내 음악", "My music"),
            Sheet.Send => T("PC → DSi", "PC → DSi"),
            Sheet.Receive => T("DSi → PC", "DSi → PC"),
            _ => T("미디어 변환", "Media converter")
        };
        c.Text(title, R(x, y + 8, w - 230, 36), s.Ink, 19, true);
        if (page == Sheet.Music)
        {
            float field = Math.Clamp(w * .38f, 162, 350);
            var q = R(r-field,y+12,field,28);
            c.Fill(q,Mix(s.Panel,s.Dark ? Color.Black : Color.White,.57));
            c.Frame(q,c.Over("search") ? s.Accent : s.Edge);
            c.Line(q.Left+1,q.Top+1,q.Right-1,q.Top+1,A(Color.Black,24));
            using var pen = new Pen(s.Subtle, 1.45f);
            c.G.DrawEllipse(pen, q.X+8, q.Y+7, 10, 10);
            c.Line(q.X+17,q.Y+16,q.X+21,q.Y+20,s.Subtle,2);
            bool searching = MusicFilter.Length > 0;
            c.Text(searching ? MusicFilter : T("음악 검색   Ctrl+F","Search   Ctrl+F"),
                R(q.X+28,q.Y,q.Width-55,q.Height), searching ? s.Ink : s.Subtle,12.5f);
            c.Hit("search", T("제목·아티스트·앨범 검색", "Search title, artist and album"),
                q with { Width=q.Width-(searching?25:0) }, SearchMusic);
            if(searching)
            {
                var close=R(q.Right-25,q.Top,25,q.Height);
                c.Mid("×",close,s.Ink,16,true,"Tahoma");
                c.Hit("clear.filter",T("검색 해제","Clear search"),close,ClearSearch);
            }
            int count = fileList.Items.Count;
            c.Right(T($"{count:N0}곡",count == 1 ? "1 track" : $"{count:N0} tracks"),
                R(x+112,y+11,w-field-123,29),s.Subtle,12.5f);
        }
        else if (receive)
        {
            c.Key("parent", T("상위 폴더", "Parent"), R(r - 216, y + 11, 103, 31), BrowseParent,
                false, remote.Folder != "" && Idle);
            c.Key("refresh.files", T("새로고침", "Reload"), R(r - 106, y + 11, 106, 31),
                () => link.Browse(remote.Folder), false, remote.Connected && Idle);
        }
        else
        {
            bool ready = !transcode || converting == null;
            c.Key("add", T("+ 파일 추가", "+ Add files"), R(r - 216, y + 11, 103, 31), PickFiles, false, ready);
            c.Key("remove", T("목록에서 빼기", "Remove"), R(r - 106, y + 11, 106, 31), RemoveSelected,
                false, ready && selected.Length > 0, T("원본은 유지됩니다.", "Keeps originals on disk."), 12.4f);
        }
        var row = R(x, y + 47, w, 25);
        string note = page switch
        {
            Sheet.Music => T("MP3 · FLAC   /   더블 클릭으로 재생", "MP3 · FLAC   /   Double-click to play"),
            Sheet.Send => T("파일을 끌어 놓고 전송할 폴더를 선택하세요.", "Drop files here and choose a destination."),
            Sheet.Receive => remote.Connected ? "SD   /   " + remote.Folder.Replace("/", "   /   ") : T("Wi-Fi 연결 대기", "Waiting for Wi-Fi"),
            _ => T("동영상 · 사진 · 만화 · PDF · 전자책 · 문서", "Video · Photos · Comics · PDF · Books · Documents")
        };
        if (page==Sheet.Music)
        {
            float leftWidth=Math.Min(286,(w-12)*.51f), rightWidth=Math.Min(254,w-leftWidth-10);
            c.Key("add",T("+ 파일", "+ Files"),R(x,row.Top,leftWidth*.31f-3,23),PickFiles,size:12);
            c.Key("import.folder",T("+ 폴더", "+ Folder"),R(x+leftWidth*.31f,row.Top,leftWidth*.32f-3,23),ImportFolder,size:12);
            c.Key("remove",T("목록에서 빼기","Remove"),R(x+leftWidth*.63f,row.Top,leftWidth*.37f,23),RemoveSelected,
                  false,selected.Length>0,T("원본은 유지됩니다.","Keep the original files."),11.5f);
            c.Key("playlist.load",T("목록 불러오기","Load playlist"),R(r-rightWidth,row.Top,rightWidth/2-2,23),LoadPlaylist,size:12);
            c.Key("playlist.save",T("목록 저장","Save playlist"),R(r-rightWidth/2+2,row.Top,rightWidth/2-2,23),SavePlaylist,
                false,fileList.Items.Count>0,T("M3U8 재생 목록 저장", "Save an M3U8 playlist"),12);
        }
        else
        {
            c.Text(note, R(row.X, row.Y, w - 93, row.Height), s.Subtle, 12.5f);
            c.Right($"{fileList.Items.Count}  {T("개", "files")}", row, s.Accent, 13, true);
        }
        var head = R(x, table.Y - 25, w, 25);
        c.Grad(head, Mix(s.Background, s.Panel, .35), Mix(s.Background, s.Edge, .32));
        c.Frame(head, s.Edge);
        if (LibraryLayout && page == Sheet.Music) DrawTrackHeader(c, head);
        else
        {
            c.Mid("#", R(x + 2, head.Y, 40, 25), s.Subtle, 11, true, "Tahoma");
            c.Text(T("이름", "File"), R(x + 70, head.Y, w - 251, 25), s.Ink, 12, true);
            c.Text(page == Sheet.Send ? T("대상 폴더", "Destination") : T("형식", "Type"), R(r - 183, head.Y, 89, 25), s.Ink, 12, true);
            c.Right(T("크기", "Size"), R(r - 92, head.Y, 74, 25), s.Ink, 12, true);
        }
        c.Fill(table, s.Panel);
        c.Frame(table, s.Edge);
        if (fileList.Items.Count == 0)
        {
            if (LibraryLayout)
            {
                c.Grad(In(table,1),Mix(s.Panel,s.Background,.52),s.Panel);
                for (float t=table.Top+32; t < table.Bottom-1; t+=31)
                    c.Line(table.Left+1,t,table.Right-1,t,A(s.Edge,43));
            }
            else c.Sprite("bot_flow", In(table, 1), R(0, 41, 256, 101));
            float d = Math.Min(102, table.Height * .40f), mid = table.Left + table.Width / 2;
            c.Image(s[page == Sheet.Music ? "art_note" : "art_folder"],
                R(mid - d / 2, table.Top + table.Height * .43f - d / 2, d, d), pixel: s.Id == "arcade");
            string prompt = page switch
            {
                Sheet.Music => T("듣고 싶은 곡을 추가하세요", "Add a song to start listening"),
                Sheet.Send => T("DSi로 보낼 파일 추가", "Add files to send to DSi"),
                Sheet.Convert => T("변환할 파일 추가", "Add files to convert"),
                _ => !remote.Connected ? T("DSi 연결하기", "Connect a DSi") :
                    remote.Listing ? T("불러오는 중…", "Loading…") : T("빈 폴더   ·   상위로", "Empty folder   ·   Up")
            };
            bool filtered = page == Sheet.Music && MusicFilter.Length > 0;
            if (filtered) prompt = T("검색 결과 없음 · 필터 해제","No matches · Clear filter");
            c.Key("empty", prompt, R(mid - 119, Math.Min(table.Bottom-40, table.Top+table.Height*.74f), 238, 34),
                () => { if (filtered) ClearSearch(); else if (!receive) PickFiles(); else if (!remote.Connected) DevicePage(false); else BrowseParent(); },
                true, !receive || !remote.Listing);
        }
        float bottom = table.Bottom + 9;
        if (transcode)
        {
            var labels = PresetLabels();
            int preset = Array.IndexOf(Presets, prefs.Preset);
            bool ready = converting == null;
            c.Combo("preset", labels[preset], R(x, bottom, w - 155, 32),
                () => Pick("preset", labels, preset, i => prefs.Preset = Presets[i]), ready);
            c.Combo("minutes", prefs.Minutes + T("분씩 나누기", " min parts"), R(r - 147, bottom, 147, 32),
                () => Pick("minutes", Enumerable.Range(1, 20).Select(i => i + T("분", " min")).ToArray(),
                         prefs.Minutes - 1, i => prefs.Minutes = i + 1), ready);
            bottom += 39;
        }
        if (receive || transcode)
        {
            string folder = transcode ? ExportFolder : remote.Inbox;
            c.Text(folder, R(x, bottom, w - 162, 30), s.Ink, 12);
            c.Key("change.dir", T("바꾸기", "Change"), R(r - 154, bottom, 75, 29), () => PickFolder(transcode),
                false, transcode ? converting == null : Idle);
            c.Key("open.dir", T("열기", "Open"), R(r - 74, bottom, 74, 29), () => OpenFolder(folder));
        }
        else if (page == Sheet.Send)
        {
            string[] paths = ["auto", .. TransferPaths.Roots];
            string[] shown = [T("자동 분류", "Automatic"), .. TransferPaths.Roots.Select(p => "/" + p)];
            int index = Array.IndexOf(paths, destination);
            c.Combo("target", shown[index], R(x, bottom, 144, 29),
                () => Pick("target", shown, index, i => { destination = paths[i]; ShowFiles(); }));
            c.Right(T("같은 이름의 파일은 건너뜁니다.", "Existing files are skipped."), R(x + 151, bottom, w - 151, 29), s.Subtle, 12.5f);
        }
        else
        {
            string info = selected.Length > 0 ? T($"{selected.Length}곡 선택", $"{selected.Length} selected") :
                T("곡을 두 번 누르면 바로 재생합니다.", "Double-click a track to play.");
            c.Text(info,R(x,bottom,w-164,30),s.Subtle,12.5f);
            c.Key("selection.send",T("선택곡 바로 전송","Send selected now"),R(r-156,bottom,156,28),
                  SendSelection, false, remote.Connected && Idle && selected.Length>0, size:12);
        }
        float by = bottom + 39, bw = (w - 14) / 3;
        RectangleF Btn(int i) => R(x + (bw + 7) * i, by, bw, 39);
        if (page == Sheet.Music)
        {
            c.Key("music.play", T("선택 재생", "Play selected"), Btn(0), OpenSelected, true, selected.Length > 0 && !USB);
            c.Key("music.send", T("보내기에 추가", "Add to Send"), Btn(1),
                () => QueueForSend(selected.Select(r => r.Path)), false, selected.Length > 0);
            c.Key("music.clear", MusicFilter.Length == 0 ? T("목록 비우기", "Clear list") : T("검색곡 빼기", "Remove matches"), Btn(2), () => { SelectAllRows(); RemoveSelected(); },
                false, fileList.Items.Count != 0, T("현재 표시한 곡만 목록에서 뺍니다. 원본 파일은 유지됩니다.", "Remove visible tracks from the list. Keep the files."));
        }
        else if (page == Sheet.Send)
        {
            c.Key("send", remote.Connected ? T("모두 보내기", "Send all") : T("DSi 연결", "Connect DSi"), Btn(0), Send, true,
                !remote.Connected || Idle && send.Count != 0);
            c.Key("send.clear", T("목록 비우기", "Clear list"), Btn(1), () => { send.Clear(); ShowFiles(); }, false, send.Count > 0 && Idle);
            if (remote.Busy || remote.Pending > 0)
                c.Key("cancel.send", T("전송 취소", "Cancel"), Btn(2), link.Cancel);
            else c.Key("send.selected", T("선택 보내기", "Send selected"), Btn(2),
                () => SendFiles(selected.Select(r => r.Path).ToArray()), false, remote.Connected && Idle && selected.Length > 0);
        }
        else if (page == Sheet.Receive)
        {
            bool musicChosen = selected.Any(i => i.Entry is { Directory: false } && TransferPaths.Audio(i.Path));
            bool folder = selected.Length == 1 && selected[0].Entry is { Directory: true };
            c.Key("receive", folder ? T("폴더 열기", "Open folder") : T("선택 받기", "Download"), Btn(0),
                () => { if (folder) OpenSelected(); else Receive(); }, true,
                Idle && (folder || selected.Any(i => i.Entry is { Directory: false })));
            c.Key("remote.play", T("DSi에서 재생", "Play on DSi"), Btn(1), () => OnDevice(true), false, musicChosen && Idle);
            c.Key("remote.queue", T("대기열 추가", "Queue on DSi"), Btn(2), () => OnDevice(false), false, musicChosen && Idle);
        }
        else
        {
            c.Key("convert", converting == null ? T("변환 시작", "Convert") : T("변환 취소", "Cancel"), Btn(0),
                () => { if (converting == null) BeginConversion(); else converting.Cancel(); }, true, convert.Count > 0);
            c.Key("convert.send", T("보내기에 추가", "Queue results"), Btn(1), () => QueueForSend(converted),
                  false, converted.Count > 0 && converting == null);
            c.Key("convert.log", T("변환 기록", "Results"), Btn(2), () => MessageBox.Show(this, conversionSummary, Text),
                  false, conversionSummary != null);
        }
    }

    private void SelectAllRows()
    {
        fileList.BeginUpdate();
        try { for (int i = 0; i < fileList.Items.Count; i++) fileList.SetSelected(i, true); }
        finally { fileList.EndUpdate(); }
    }

    private async void BeginConversion()
    {
        if (converting != null || convert.Count == 0) return;
        using var cancel = converting = new CancellationTokenSource();
        string[] batch = convert.ToArray();
        converted.Clear();
        var messages = new Queue<string>();
        var finished = new List<(string Source, string Output)>();
        conversionSummary = null;
        Notify(T("변환을 준비합니다.", "Preparing the converter."), 1400);
        try
        {
            IProgress<string> report = new Progress<string>(line =>
            {
                if (cancel != converting || IsDisposed) return;
                conversionText = line.Trim();
                if (!line.Contains("frame="))
                {
                    if (messages.Count >= 30) messages.Dequeue();
                    messages.Enqueue(line);
                }
                Invalidate();
            });
            using var engine = await Task.Run(() => new Engine(), cancel.Token);
            var results = await MediaWorker.ConvertAsync(engine.FileName, batch, ExportFolder, prefs.Preset, prefs.Minutes, report, cancel.Token,
                prefs.English, (src, dst) => finished.Add((src, dst)));
            string headline = T($"결과 파일 {results.Length}개   ·   변환 기록에서 확인할 수 있습니다.",
                              $"{results.Length} output files. See Results for details.");
            conversionSummary = headline + "\n\n" + string.Join("\n", messages.TakeLast(25));
            Notify(headline, 9000);
        }
        catch (OperationCanceledException) { Notify(T("변환을 취소했습니다.", "Conversion cancelled.")); }
        catch (Exception e)
        {
            conversionSummary = e.Message;
            Notify(e.Message, 10000);
        }
        finally
        {
            // Completed files survive a cancellation. Preserve the source type when
            // a converted photo and a book both have the .dspg extension.
            foreach (var file in finished)
            {
                converted.Add(file.Output);
                if (TransferPaths.Classify(file.Source) == "photo") photoResults.Add(file.Output);
                else photoResults.Remove(file.Output);
            }
            conversionText = "";
            converting = null;
            if (closeAfterConversion) { closeAfterConversion = false; Close(); }
            else Invalidate();
        }
    }
}
